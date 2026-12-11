#include "warmpool.h"

#include <cmath>
#include <string>

#include "esphome/core/log.h"

namespace esphome::warmpool {

using namespace protocol;

static const char *const TAG = "warmpool";

static constexpr size_t MAX_FRAME = 9 + 2 * 125;          // plus grande trame FC16 possible
static constexpr uint32_t PENDING_READ_TIMEOUT_MS = 500;
static constexpr uint32_t DELIVERY_TIMEOUT_MS = 120000;   // la carte n'a jamais relu le bloc
static constexpr uint32_t CONFIRM_TIMEOUT_MS = 60000;     // relu mais pas encore vu en retour
static constexpr uint32_t PUBLISH_INTERVAL_MS = 1000;

static inline uint16_t be16(const uint8_t *p) { return static_cast<uint16_t>(p[0] << 8) | p[1]; }

// ---------------------------------------------------------------------------
// Entités
// ---------------------------------------------------------------------------

#ifdef USE_SWITCH
void WarmpoolSwitch::write_state(bool state) {
  if (this->parent_->stage_write(this->address_, state ? this->on_value_ : this->off_value_, "interrupteur")) {
    this->publish_state(state);
  } else {
    this->publish_state(!state);
  }
}
#endif

#ifdef USE_CLIMATE
climate::ClimateTraits WarmpoolClimate::traits() {
  climate::ClimateTraits traits;
  traits.add_feature_flags(climate::CLIMATE_SUPPORTS_CURRENT_TEMPERATURE | climate::CLIMATE_SUPPORTS_ACTION);
  traits.set_supported_modes({climate::CLIMATE_MODE_OFF, climate::CLIMATE_MODE_HEAT, climate::CLIMATE_MODE_COOL,
                              climate::CLIMATE_MODE_AUTO});
  traits.set_visual_min_temperature(this->min_temperature_);
  traits.set_visual_max_temperature(this->max_temperature_);
  traits.set_visual_target_temperature_step(this->temperature_step_);
  traits.set_visual_current_temperature_step(0.1f);
  return traits;
}

static optional<uint16_t> mode_to_raw(climate::ClimateMode mode) {
  switch (mode) {
    case climate::CLIMATE_MODE_COOL:
      return 0;
    case climate::CLIMATE_MODE_HEAT:
      return 1;
    case climate::CLIMATE_MODE_AUTO:
      return 2;
    default:
      return {};
  }
}

static uint16_t setpoint_register_for(uint16_t raw_mode) {
  switch (raw_mode) {
    case 0:
      return REG_TARGET_COOL;
    case 2:
      return REG_TARGET_AUTO;
    default:
      return REG_TARGET_HEAT;
  }
}

void WarmpoolClimate::control(const climate::ClimateCall &call) {
  Warmpool *pac = this->parent_;
  if (!pac->can_write()) {
    ESP_LOGW(TAG, "Commande ignorée : send_writes est désactivé (mode écoute seule)");
    this->publish_state();
    return;
  }

  // Mode demandé : 1011 marche/arrêt, 1012 mode 0/1/2 (et non plus 0x8x dans 1011/1014).
  optional<uint16_t> raw_mode;
  if (call.get_mode().has_value()) {
    const auto mode = *call.get_mode();
    if (mode == climate::CLIMATE_MODE_OFF) {
      pac->stage_write(REG_POWER, 0, "arrêt");
      pac->stage_write(REG_POWER_2, 0, "arrêt (recopie 1014)");
    } else {
      raw_mode = mode_to_raw(mode);
      if (raw_mode.has_value()) {
        pac->stage_write(REG_MODE, *raw_mode, "mode");
        pac->stage_write(REG_POWER, 1, "marche");
        pac->stage_write(REG_POWER_2, 1, "marche (recopie 1014)");
        // La consigne active (1013) suit la consigne mémorisée du nouveau mode.
        if (!call.get_target_temperature().has_value()) {
          if (auto saved = pac->get_register(setpoint_register_for(*raw_mode)); saved.has_value()) {
            pac->stage_write(REG_TARGET_MIRROR, *saved, "consigne du mode");
          }
        }
      }
    }
  }

  // Consigne : 1135/1136/1137 selon le mode, 1013 en miroir.
  if (call.get_target_temperature().has_value()) {
    const float target = *call.get_target_temperature();
    const auto raw = static_cast<uint16_t>(std::lround(target * 10.0f));
    if (!raw_mode.has_value()) {
      raw_mode = pac->get_register(REG_MODE);
    }
    pac->stage_write(REG_TARGET_MIRROR, raw, "consigne (miroir 1013)");
    pac->stage_write(setpoint_register_for(raw_mode.value_or(1)), raw, "consigne du mode");
  }

  pac->publish_all();
}
#endif

// ---------------------------------------------------------------------------
// Cycle de vie
// ---------------------------------------------------------------------------

void Warmpool::setup() {
  this->check_uart_settings(9600, 1, uart::UART_CONFIG_PARITY_NONE, 8);
  if (this->flow_control_pin_ != nullptr) {
    this->flow_control_pin_->setup();
    this->flow_control_pin_->digital_write(false);
  }
  this->high_freq_.start();
}

void Warmpool::loop() {
  const uint32_t now = millis();

  uint8_t byte;
  while (this->available() > 0 && this->read_byte(&byte)) {
    this->rx_.push_back(byte);
    this->last_byte_ms_ = now;
    while (this->try_parse_()) {
    }
  }

  if (!this->rx_.empty() && now - this->last_byte_ms_ > this->frame_timeout_ms_) {
    ESP_LOGV(TAG, "Trame incomplète abandonnée (%u octets)", (unsigned) this->rx_.size());
    this->rx_.clear();
  }

  for (auto it = this->pending_reads_.begin(); it != this->pending_reads_.end();) {
    if (now - it->second.timestamp_ms > PENDING_READ_TIMEOUT_MS) {
      it = this->pending_reads_.erase(it);
    } else {
      ++it;
    }
  }

  this->expire_staged_writes_();

  if (this->publish_needed_ && now - this->last_publish_ms_ > PUBLISH_INTERVAL_MS) {
    this->publish_all();
  }
}

void Warmpool::dump_config() {
  ESP_LOGCONFIG(TAG, "Warmpool (émulation module WiFi 0x02) :");
  LOG_PIN("  Broche DE/RE : ", this->flow_control_pin_);
  ESP_LOGCONFIG(TAG, "  Envoi des commandes : %s", YESNO(this->send_writes_));
  ESP_LOGCONFIG(TAG, "  Acquittement des écritures : %s", YESNO(this->ack_writes_));
  ESP_LOGCONFIG(TAG, "  Délai de réponse : %u ms", (unsigned) this->response_delay_ms_);
  ESP_LOGCONFIG(TAG, "  Âge max. des réglages relus : %u ms", (unsigned) this->max_snapshot_age_ms_);
  ESP_LOGCONFIG(TAG, "  Drapeaux 3011 : réglages 0x%04X, étendus 0x%04X", this->settings_flag_, this->extra_flag_);
  this->check_uart_settings(9600, 1, uart::UART_CONFIG_PARITY_NONE, 8);
}

// ---------------------------------------------------------------------------
// Réception
// ---------------------------------------------------------------------------

uint16_t Warmpool::crc16_(const uint8_t *data, size_t len) {
  uint16_t crc = 0xFFFF;
  for (size_t i = 0; i < len; i++) {
    crc ^= data[i];
    for (uint8_t bit = 0; bit < 8; bit++) {
      crc = (crc & 1U) ? static_cast<uint16_t>((crc >> 1) ^ 0xA001U) : static_cast<uint16_t>(crc >> 1);
    }
  }
  return crc;
}

bool Warmpool::crc_ok_(const uint8_t *data, size_t len) {
  if (len < 4)
    return false;
  const uint16_t remote = static_cast<uint16_t>(data[len - 2]) | (static_cast<uint16_t>(data[len - 1]) << 8);
  return crc16_(data, len - 2) == remote;
}

bool Warmpool::try_parse_() {
  auto &buf = this->rx_;
  if (buf.size() < 2)
    return false;

  const uint8_t address = buf[0];
  const uint8_t fc = buf[1];
  const bool known_fc = fc == FC_READ_HOLDING || fc == FC_WRITE_MULTIPLE || fc == (FC_READ_HOLDING | 0x80) ||
                        fc == (FC_WRITE_MULTIPLE | 0x80);
  if (address > ADDR_WIFI || !known_fc || buf.size() > MAX_FRAME) {
    buf.erase(buf.begin());
    return !buf.empty();
  }

  // Longueurs possibles selon la fonction ; la bonne est celle dont le CRC est valide.
  size_t candidates[2];
  size_t n = 0;
  if (fc & 0x80) {
    candidates[n++] = 5;
  } else if (fc == FC_READ_HOLDING) {
    candidates[n++] = 8;                         // requête
    if (buf.size() >= 3)
      candidates[n++] = 5 + buf[2];              // réponse
  } else {
    candidates[n++] = 8;                         // acquittement
    if (buf.size() >= 7)
      candidates[n++] = 9 + buf[6];              // requête
  }

  bool waiting = buf.size() < 3;  // on ne connaît pas encore toutes les longueurs possibles
  for (size_t i = 0; i < n; i++) {
    const size_t len = candidates[i];
    if (buf.size() < len) {
      waiting = true;
      continue;
    }
    if (crc_ok_(buf.data(), len)) {
      this->frames_ok_++;
      this->handle_frame_(buf.data(), len);
      buf.erase(buf.begin(), buf.begin() + len);
      return !buf.empty();
    }
  }
  if (fc == FC_WRITE_MULTIPLE && buf.size() < 7)
    waiting = true;
  if (waiting)
    return false;

  this->crc_errors_++;
  ESP_LOGV(TAG, "CRC invalide, resynchronisation");
  buf.erase(buf.begin());
  return !buf.empty();
}

void Warmpool::handle_frame_(const uint8_t *frame, size_t len) {
  const uint8_t address = frame[0];
  const uint8_t fc = frame[1];
  ESP_LOGVV(TAG, "Trame : %s", format_hex_pretty(frame, len).c_str());

  if (fc & 0x80)
    return;

  if (fc == FC_READ_HOLDING) {
    if (len == 8) {
      this->handle_read_request_(address, be16(frame + 2), be16(frame + 4));
    } else {
      this->handle_read_response_(address, frame + 3, frame[2]);
    }
  } else if (fc == FC_WRITE_MULTIPLE && len > 8) {
    const uint16_t start = be16(frame + 2);
    const uint16_t count = be16(frame + 4);
    if (frame[6] == count * 2) {
      this->handle_write_request_(address, start, count, frame + 7);
      if (address == ADDR_WIFI && this->ack_writes_ && this->send_writes_) {
        std::vector<uint8_t> ack(frame, frame + 6);
        this->send_frame_(ack);
      }
    }
  }
}

void Warmpool::handle_read_request_(uint8_t address, uint16_t start, uint16_t count) {
  this->pending_reads_[address] = {start, count, millis()};
  if (address == ADDR_WIFI) {
    this->answer_wifi_read_(start, count);
  }
}

void Warmpool::handle_read_response_(uint8_t address, const uint8_t *data, uint8_t byte_count) {
  auto it = this->pending_reads_.find(address);
  if (it == this->pending_reads_.end())
    return;
  const PendingRead request = it->second;
  this->pending_reads_.erase(it);

  if (address == ADDR_WIFI) {
    // Nos propres réponses ne sont normalement pas reçues (MAX485 en émission).
    // Si on en voit une, un autre module répond peut-être aussi à l'adresse 0x02.
    ESP_LOGV(TAG, "Réponse de l'esclave 0x02 reçue (écho ou autre module ?)");
    return;
  }
  if (byte_count != request.count * 2)
    return;
  // Réponse de l'afficheur : c'est la référence des réglages en cours.
  this->store_registers_(request.start, request.count, data);
}

void Warmpool::handle_write_request_(uint8_t address, uint16_t start, uint16_t count, const uint8_t *data) {
  ESP_LOGV(TAG, "Écriture FC16 vers 0x%02X : %u registres depuis %u", address, count, start);
  this->store_registers_(start, count, data);
}

RegisterBlock *Warmpool::find_block_(uint16_t address) {
  for (RegisterBlock *block : {&this->settings_, &this->extra_, &this->live_, &this->display_status_}) {
    if (block->contains(address))
      return block;
  }
  return nullptr;
}

const RegisterBlock *Warmpool::find_block_(uint16_t address) const {
  return const_cast<Warmpool *>(this)->find_block_(address);
}

void Warmpool::store_registers_(uint16_t start, uint16_t count, const uint8_t *data) {
  RegisterBlock *block = this->find_block_(start);
  if (block == nullptr)
    return;
  for (uint16_t i = 0; i < count; i++) {
    const uint16_t address = start + i;
    if (!block->contains(address))
      break;
    block->values[address - block->start] = be16(data + 2 * i);
  }
  if (start == block->start && count >= BLOCK_SIZE) {
    if (!block->complete)
      ESP_LOGI(TAG, "Bloc %u relu en entier pour la première fois", block->start);
    block->complete = true;
    block->updated_ms = millis();
  }
  this->publish_needed_ = true;
}

optional<uint16_t> Warmpool::get_register(uint16_t address) const {
  auto staged = this->staged_.find(address);
  if (staged != this->staged_.end())
    return staged->second.value;
  const RegisterBlock *block = this->find_block_(address);
  if (block == nullptr || !block->complete)
    return {};
  return block->values[address - block->start];
}

// ---------------------------------------------------------------------------
// Écritures préparées
// ---------------------------------------------------------------------------

bool Warmpool::stage_write(uint16_t address, uint16_t value, const char *reason) {
  if (!this->send_writes_) {
    ESP_LOGW(TAG, "Écriture %u=%u refusée : send_writes est désactivé", address, value);
    return false;
  }
  const bool in_settings = this->settings_.contains(address) && address > SETTINGS_START + 9;
  const bool in_extra = this->extra_.contains(address);
  if (!in_settings && !in_extra) {
    ESP_LOGW(TAG, "Registre %u non inscriptible (blocs 1011-1090 et 1091-1180 seulement)", address);
    return false;
  }
  this->staged_[address] = {value, millis(), 0};
  ESP_LOGD(TAG, "Écriture préparée %u = %u (%s)", address, value, reason);
  this->publish_needed_ = true;
  return true;
}

bool Warmpool::has_staged_in_(const RegisterBlock &block, bool undelivered_only) const {
  for (const auto &entry : this->staged_) {
    if (block.contains(entry.first) && (!undelivered_only || entry.second.delivered_ms == 0))
      return true;
  }
  return false;
}

void Warmpool::expire_staged_writes_() {
  const uint32_t now = millis();
  for (auto it = this->staged_.begin(); it != this->staged_.end();) {
    const uint16_t address = it->first;
    const StagedWrite &w = it->second;
    const RegisterBlock *block = this->find_block_(address);
    bool drop = false;
    if (w.delivered_ms == 0) {
      if (now - w.staged_ms > DELIVERY_TIMEOUT_MS) {
        ESP_LOGW(TAG, "Écriture %u=%u abandonnée : la carte n'a pas relu le bloc %u", address, w.value,
                 block != nullptr ? block->start : 0);
        drop = true;
      }
    } else if (block != nullptr && block->updated_ms > w.delivered_ms &&
               block->values[address - block->start] == w.value) {
      ESP_LOGI(TAG, "Écriture %u=%u confirmée par le bus", address, w.value);
      drop = true;
    } else if (now - w.delivered_ms > CONFIRM_TIMEOUT_MS) {
      ESP_LOGW(TAG, "Écriture %u=%u relue par la carte mais jamais confirmée", address, w.value);
      drop = true;
    }
    if (drop) {
      it = this->staged_.erase(it);
      this->publish_needed_ = true;
    } else {
      ++it;
    }
  }
}

// ---------------------------------------------------------------------------
// Réponses de l'esclave 0x02
// ---------------------------------------------------------------------------

static bool fresh(const RegisterBlock &block, uint32_t max_age) {
  return block.complete && millis() - block.updated_ms <= max_age;
}

uint16_t Warmpool::status_flags_() const {
  if (fresh(this->settings_, this->max_snapshot_age_ms_) && this->has_staged_in_(this->settings_, true))
    return this->settings_flag_;
  if (fresh(this->extra_, this->max_snapshot_age_ms_) && this->has_staged_in_(this->extra_, true))
    return this->extra_flag_;
  return 0;
}

void Warmpool::build_status_block_(std::vector<uint16_t> &out) {
  out.assign(BLOCK_SIZE, 0);
  const bool display = this->display_status_.complete;
  for (size_t i = 0; i < DEFAULT_STATUS_HEADER.size(); i++)
    out[i] = display ? this->display_status_.values[i] : DEFAULT_STATUS_HEADER[i];
  if (display) {
    for (uint16_t reg : {REG_CLOCK_HOUR, REG_CLOCK_MINUTE, REG_CLOCK_SECOND})
      out[reg - STATUS_START] = this->display_status_.values[reg - STATUS_START];
  }
  out[REG_STATUS_FLAGS - STATUS_START] = this->status_flags_();
}

bool Warmpool::build_settings_block_(RegisterBlock &block, std::vector<uint16_t> &out, bool &delivered) {
  // Jamais de bloc figé ni de zéros : on ne répond qu'avec les réglages réellement
  // lus sur le bus, pour ne pas écraser les paramètres installateur.
  if (!fresh(block, this->max_snapshot_age_ms_))
    return false;
  out.assign(block.values.begin(), block.values.end());
  const uint32_t now = millis();
  for (auto &entry : this->staged_) {
    if (!block.contains(entry.first))
      continue;
    out[entry.first - block.start] = entry.second.value;
    if (entry.second.delivered_ms == 0) {
      entry.second.delivered_ms = now;
      delivered = true;
    }
  }
  return true;
}

void Warmpool::answer_wifi_read_(uint16_t start, uint16_t count) {
  if (!this->send_writes_)
    return;

  RegisterBlock *block = this->find_block_(start);
  if (block == nullptr || block == &this->live_ || start + count > block->start + BLOCK_SIZE) {
    this->skipped_reads_++;
    ESP_LOGV(TAG, "Lecture 0x02 hors blocs émulés : %u x%u", start, count);
    return;
  }

  std::vector<uint16_t> values;
  bool delivered = false;
  const uint16_t flags = this->status_flags_();
  if (block == &this->display_status_) {
    this->build_status_block_(values);
  } else if (!this->build_settings_block_(*block, values, delivered)) {
    this->skipped_reads_++;
    ESP_LOGD(TAG, "Lecture du bloc %u ignorée : réglages pas encore relus sur le bus", block->start);
    return;
  }

  std::vector<uint8_t> frame;
  frame.reserve(5 + count * 2);
  frame.push_back(ADDR_WIFI);
  frame.push_back(FC_READ_HOLDING);
  frame.push_back(static_cast<uint8_t>(count * 2));
  for (uint16_t i = 0; i < count; i++) {
    const uint16_t v = values[start - block->start + i];
    frame.push_back(static_cast<uint8_t>(v >> 8));
    frame.push_back(static_cast<uint8_t>(v & 0xFF));
  }
  this->send_frame_(frame);
  this->answered_reads_++;

  if (block == &this->display_status_ && flags != 0) {
    ESP_LOGD(TAG, "3011 = 0x%04X : demande de relecture envoyée", flags);
  }
  if (delivered) {
    ESP_LOGI(TAG, "Réglages modifiés transmis à la carte mère (bloc %u)", block->start);
    this->publish_needed_ = true;
  }
}

void Warmpool::send_frame_(std::vector<uint8_t> &frame) {
  const uint16_t crc = crc16_(frame.data(), frame.size());
  frame.push_back(static_cast<uint8_t>(crc & 0xFF));
  frame.push_back(static_cast<uint8_t>(crc >> 8));

  delay(this->response_delay_ms_);
  if (this->flow_control_pin_ != nullptr)
    this->flow_control_pin_->digital_write(true);
  this->write_array(frame);
  this->flush();
  if (this->flow_control_pin_ != nullptr) {
    // flush() rend la main quand la FIFO est vide : on attend la sortie du dernier octet.
    delayMicroseconds(12000000UL / this->parent_->get_baud_rate());
    this->flow_control_pin_->digital_write(false);
  }
  ESP_LOGV(TAG, "Émis : %s", format_hex_pretty(frame).c_str());
}

// ---------------------------------------------------------------------------
// Publication
// ---------------------------------------------------------------------------

void Warmpool::publish_all() {
  this->publish_needed_ = false;
  this->last_publish_ms_ = millis();

#ifdef USE_SENSOR
  for (auto &s : this->sensors_) {
    auto raw = this->get_register(s.address);
    if (!raw.has_value() || (s.last.has_value() && *s.last == *raw))
      continue;
    s.last = raw;
    const float value = s.is_signed ? static_cast<float>(static_cast<int16_t>(*raw)) : static_cast<float>(*raw);
    s.sensor->publish_state(value * s.multiply);
  }
#endif

#ifdef USE_BINARY_SENSOR
  for (auto &b : this->binary_sensors_) {
    auto raw = this->get_register(b.address);
    if (raw.has_value())
      b.sensor->publish_state((*raw & b.mask) != 0);
  }
#endif

#ifdef USE_TEXT_SENSOR
  if (this->faults_text_sensor_ != nullptr && this->live_.complete) {
    std::string text;
    for (const auto &f : FAULTS) {
      if ((this->live_.values[f.address - LIVE_START] & f.mask) == 0)
        continue;
      if (!text.empty())
        text += ", ";
      text += f.code;
    }
    if (text.empty())
      text = "aucun";
    if (this->faults_text_sensor_->get_state() != text)
      this->faults_text_sensor_->publish_state(text);
  }
  if (this->bus_state_text_sensor_ != nullptr) {
    std::string text;
    if (!this->live_.complete) {
      text = "en attente du bus";
    } else if (!this->send_writes_) {
      text = "écoute seule";
    } else if (!fresh(this->settings_, this->max_snapshot_age_ms_)) {
      text = "réglages non relus";
    } else if (!this->staged_.empty()) {
      text = "commande en cours";
    } else {
      text = "ok";
    }
    if (this->bus_state_text_sensor_->get_state() != text)
      this->bus_state_text_sensor_->publish_state(text);
  }
#endif

#ifdef USE_SWITCH
  for (auto *sw : this->switches_) {
    auto raw = this->get_register(sw->get_register());
    if (raw.has_value() && sw->state != (*raw == sw->get_on_value()))
      sw->publish_state(*raw == sw->get_on_value());
  }
#endif

#ifdef USE_CLIMATE
  this->publish_climate_();
#endif
}

#ifdef USE_CLIMATE
void Warmpool::publish_climate_() {
  if (this->climate_ == nullptr)
    return;
  auto *c = this->climate_;
  bool changed = false;

  if (auto t = this->get_register(REG_WATER_IN); t.has_value()) {
    const float value = static_cast<int16_t>(*t) / 10.0f;
    if (std::isnan(c->current_temperature) || std::fabs(c->current_temperature - value) > 0.05f) {
      c->current_temperature = value;
      changed = true;
    }
  }

  // Une commande en attente prime sur l'état diffusé, pour éviter le retour en arrière de l'interface.
  auto staged_or = [this](uint16_t command, uint16_t status) -> optional<uint16_t> {
    if (this->staged_.count(command))
      return this->staged_.at(command).value;
    if (auto v = this->get_register(status); v.has_value())
      return v;
    return this->get_register(command);
  };

  auto power = staged_or(REG_POWER, REG_POWER_STATUS);
  auto raw_mode = staged_or(REG_MODE, REG_MODE_STATUS);
  climate::ClimateMode mode = c->mode;
  if (power.has_value() && *power == 0) {
    mode = climate::CLIMATE_MODE_OFF;
  } else if (power.has_value() && raw_mode.has_value()) {
    mode = *raw_mode == 0 ? climate::CLIMATE_MODE_COOL
                          : (*raw_mode == 2 ? climate::CLIMATE_MODE_AUTO : climate::CLIMATE_MODE_HEAT);
  }
  if (mode != c->mode) {
    c->mode = mode;
    changed = true;
  }

  optional<uint16_t> target = this->get_register(setpoint_register_for(raw_mode.value_or(1)));
  if (!target.has_value())
    target = this->get_register(REG_TARGET_MIRROR);
  if (target.has_value()) {
    const float value = *target / 10.0f;
    if (std::isnan(c->target_temperature) || std::fabs(c->target_temperature - value) > 0.05f) {
      c->target_temperature = value;
      changed = true;
    }
  }

  climate::ClimateAction action = climate::CLIMATE_ACTION_IDLE;
  if (mode == climate::CLIMATE_MODE_OFF) {
    action = climate::CLIMATE_ACTION_OFF;
  } else if (auto outputs = this->get_register(REG_OUTPUTS); outputs.has_value() && (*outputs & 0x0001U)) {
    if (mode == climate::CLIMATE_MODE_COOL) {
      action = climate::CLIMATE_ACTION_COOLING;
    } else if (mode == climate::CLIMATE_MODE_AUTO && !std::isnan(c->current_temperature) &&
               !std::isnan(c->target_temperature) && c->current_temperature > c->target_temperature) {
      action = climate::CLIMATE_ACTION_COOLING;
    } else {
      action = climate::CLIMATE_ACTION_HEATING;
    }
  }
  if (action != c->action) {
    c->action = action;
    changed = true;
  }

  if (changed)
    c->publish_state();
}
#endif

}  // namespace esphome::warmpool

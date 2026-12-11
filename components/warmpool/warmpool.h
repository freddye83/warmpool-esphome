#pragma once

#include <array>
#include <map>
#include <vector>

#include "esphome/core/component.h"
#include "esphome/core/hal.h"
#include "esphome/core/helpers.h"
#include "esphome/components/uart/uart.h"

#ifdef USE_SENSOR
#include "esphome/components/sensor/sensor.h"
#endif
#ifdef USE_BINARY_SENSOR
#include "esphome/components/binary_sensor/binary_sensor.h"
#endif
#ifdef USE_TEXT_SENSOR
#include "esphome/components/text_sensor/text_sensor.h"
#endif
#ifdef USE_SWITCH
#include "esphome/components/switch/switch.h"
#endif
#ifdef USE_CLIMATE
#include "esphome/components/climate/climate.h"
#endif

#include "protocol.h"

namespace esphome::warmpool {

/// Copie d'un bloc de 90 registres tel qu'il a été vu sur le bus.
struct RegisterBlock {
  uint16_t start;
  std::array<uint16_t, protocol::BLOCK_SIZE> values{};
  bool complete{false};     // le bloc entier a été vu au moins une fois
  uint32_t updated_ms{0};   // dernière mise à jour complète

  bool contains(uint16_t address) const { return address >= start && address < start + protocol::BLOCK_SIZE; }
};

struct PendingRead {
  uint16_t start;
  uint16_t count;
  uint32_t timestamp_ms;
};

/// Modification demandée par Home Assistant, superposée aux réglages lus sur le bus.
struct StagedWrite {
  uint16_t value;
  uint32_t staged_ms;
  uint32_t delivered_ms;  // 0 tant que la carte mère n'a pas relu le bloc
};

class Warmpool;

#ifdef USE_SENSOR
struct RegisterSensor {
  sensor::Sensor *sensor;
  uint16_t address;
  float multiply;
  bool is_signed;
  optional<uint16_t> last;
};
#endif

#ifdef USE_BINARY_SENSOR
struct RegisterBinarySensor {
  binary_sensor::BinarySensor *sensor;
  uint16_t address;
  uint16_t mask;
};
#endif

#ifdef USE_SWITCH
class WarmpoolSwitch : public switch_::Switch, public Parented<Warmpool> {
 public:
  void set_register(uint16_t address) { this->address_ = address; }
  void set_values(uint16_t on_value, uint16_t off_value) {
    this->on_value_ = on_value;
    this->off_value_ = off_value;
  }
  uint16_t get_register() const { return this->address_; }
  uint16_t get_on_value() const { return this->on_value_; }

 protected:
  void write_state(bool state) override;
  uint16_t address_{0};
  uint16_t on_value_{1};
  uint16_t off_value_{0};
};
#endif

#ifdef USE_CLIMATE
class WarmpoolClimate : public climate::Climate, public Parented<Warmpool> {
 public:
  void set_temperature_range(float min, float max, float step) {
    this->min_temperature_ = min;
    this->max_temperature_ = max;
    this->temperature_step_ = step;
  }
  climate::ClimateTraits traits() override;

 protected:
  void control(const climate::ClimateCall &call) override;
  float min_temperature_{15.0f};
  float max_temperature_{40.0f};
  float temperature_step_{0.5f};
};
#endif

class Warmpool : public Component, public uart::UARTDevice {
 public:
  void setup() override;
  void loop() override;
  void dump_config() override;
  float get_setup_priority() const override { return setup_priority::BUS - 0.5f; }

  // Configuration
  void set_flow_control_pin(GPIOPin *pin) { this->flow_control_pin_ = pin; }
  void set_send_writes(bool send) { this->send_writes_ = send; }
  void set_ack_writes(bool ack) { this->ack_writes_ = ack; }
  void set_response_delay(uint32_t ms) { this->response_delay_ms_ = ms; }
  void set_frame_timeout(uint32_t ms) { this->frame_timeout_ms_ = ms; }
  void set_max_snapshot_age(uint32_t ms) { this->max_snapshot_age_ms_ = ms; }
  void set_settings_flag(uint16_t flag) { this->settings_flag_ = flag; }
  void set_extra_flag(uint16_t flag) { this->extra_flag_ = flag; }
  void set_write_mode_setpoints(bool write) { this->write_mode_setpoints_ = write; }
  void set_write_power_mirror(bool write) { this->write_power_mirror_ = write; }

#ifdef USE_SENSOR
  void add_sensor(sensor::Sensor *sens, uint16_t address, float multiply, bool is_signed) {
    this->sensors_.push_back({sens, address, multiply, is_signed, {}});
  }
#endif
#ifdef USE_BINARY_SENSOR
  void add_binary_sensor(binary_sensor::BinarySensor *sens, uint16_t address, uint16_t mask) {
    this->binary_sensors_.push_back({sens, address, mask});
  }
#endif
#ifdef USE_TEXT_SENSOR
  void set_faults_text_sensor(text_sensor::TextSensor *sens) { this->faults_text_sensor_ = sens; }
  void set_bus_state_text_sensor(text_sensor::TextSensor *sens) { this->bus_state_text_sensor_ = sens; }
#endif
#ifdef USE_SWITCH
  void add_switch(WarmpoolSwitch *sw) { this->switches_.push_back(sw); }
#endif
#ifdef USE_CLIMATE
  void set_climate(WarmpoolClimate *climate) { this->climate_ = climate; }
#endif

  /// Valeur d'un registre : écriture en attente, sinon dernière valeur vue sur le bus.
  optional<uint16_t> get_register(uint16_t address) const;
  /// Prépare une écriture dans les blocs 1001 ou 1091. Renvoie false si l'adresse n'est pas inscriptible.
  bool stage_write(uint16_t address, uint16_t value, const char *reason);
  bool can_write() const { return this->send_writes_; }
  void publish_all();

 protected:
  // Réception
  bool try_parse_();
  void handle_frame_(const uint8_t *frame, size_t len);
  void handle_read_request_(uint8_t address, uint16_t start, uint16_t count);
  void handle_read_response_(uint8_t address, const uint8_t *data, uint8_t byte_count);
  void handle_write_request_(uint8_t address, uint16_t start, uint16_t count, const uint8_t *data);
  void store_registers_(uint16_t start, uint16_t count, const uint8_t *data);
  RegisterBlock *find_block_(uint16_t address);
  const RegisterBlock *find_block_(uint16_t address) const;

  // Émission (esclave 0x02)
  void answer_wifi_read_(uint16_t start, uint16_t count);
  bool build_settings_block_(RegisterBlock &block, std::vector<uint16_t> &out, bool &delivered);
  void build_status_block_(std::vector<uint16_t> &out);
  uint16_t status_flags_() const;
  void send_frame_(std::vector<uint8_t> &frame);
  void expire_staged_writes_();
  bool has_staged_in_(const RegisterBlock &block, bool undelivered_only) const;

  static uint16_t crc16_(const uint8_t *data, size_t len);
  static bool crc_ok_(const uint8_t *data, size_t len);

  GPIOPin *flow_control_pin_{nullptr};
  bool send_writes_{false};
  bool ack_writes_{true};
  bool write_mode_setpoints_{true};
  bool write_power_mirror_{true};
  uint32_t response_delay_ms_{5};
  uint32_t frame_timeout_ms_{15};
  uint32_t max_snapshot_age_ms_{60000};
  uint16_t settings_flag_{0x0001};
  uint16_t extra_flag_{0x0010};

  std::vector<uint8_t> rx_;
  uint32_t last_byte_ms_{0};
  std::map<uint8_t, PendingRead> pending_reads_;
  HighFrequencyLoopRequester high_freq_;

  RegisterBlock settings_{protocol::SETTINGS_START};
  RegisterBlock extra_{protocol::EXTRA_START};
  RegisterBlock live_{protocol::LIVE_START};
  RegisterBlock display_status_{protocol::STATUS_START};
  std::map<uint16_t, StagedWrite> staged_;

  // Statistiques
  uint32_t frames_ok_{0};
  uint32_t crc_errors_{0};
  uint32_t answered_reads_{0};
  uint32_t skipped_reads_{0};
  uint32_t last_publish_ms_{0};
  bool publish_needed_{false};

#ifdef USE_SENSOR
  std::vector<RegisterSensor> sensors_;
#endif
#ifdef USE_BINARY_SENSOR
  std::vector<RegisterBinarySensor> binary_sensors_;
#endif
#ifdef USE_TEXT_SENSOR
  text_sensor::TextSensor *faults_text_sensor_{nullptr};
  text_sensor::TextSensor *bus_state_text_sensor_{nullptr};
#endif
#ifdef USE_SWITCH
  std::vector<WarmpoolSwitch *> switches_;
#endif
#ifdef USE_CLIMATE
  WarmpoolClimate *climate_{nullptr};
  void publish_climate_();
#endif
};

}  // namespace esphome::warmpool

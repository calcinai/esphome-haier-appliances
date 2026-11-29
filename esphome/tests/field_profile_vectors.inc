// Synthetic fixture derived from official DH8060C1 profile v1.0.1; no live UART data.
static constexpr char PROFILE_TYPE_ID[] = "201c51890c31c308311100218001534700000000000000000000000000000040";
static const std::vector<uint8_t> PROFILE_ID_BYTES = {32,28,81,137,12,49,195,8,49,17,0,33,128,1,83,71,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,64};
static const std::vector<uint8_t> PROFILE_DATA = {0,184,28,5,0,7,18,52,0,123,4,2,5,0,1,1,3,5,0,45,1,63,0,85,18,52,37,37,37,37,4,210,2,166,1,35,69,103,137,171,205,239,16,32,48,64,7,8,161,178,195,10,9,10};
static constexpr size_t NUMERIC_COUNT = 28, BINARY_COUNT = 22;
void configure_profile(HaierAppliance &appliance, std::array<sensor::Sensor, NUMERIC_COUNT> &numeric,
                       std::array<binary_sensor::BinarySensor, BINARY_COUNT> &binary, uint16_t profile_index = 0xffff) {
  if (profile_index == 0xffff) appliance.set_expected_type_id(PROFILE_TYPE_ID);
  appliance.add_numeric_field(&numeric[0], 1, 1, 1, 1, 1.0f, 0.0f, {0x6D01,0x7D01}, {{1,1.0f},{0,2.0f}}, profile_index); // runningMode
  appliance.add_numeric_field(&numeric[1], 2, 1, 0, 8, 1.0f, 0.0f, {0x6D01,0x7D01}, {{0,0.0f},{1,1.0f},{2,2.0f},{3,3.0f},{4,4.0f},{5,5.0f},{6,6.0f},{7,7.0f},{8,8.0f},{9,9.0f},{10,10.0f},{11,11.0f},{12,12.0f},{13,13.0f},{14,14.0f},{15,15.0f},{16,16.0f},{17,17.0f},{18,18.0f},{19,19.0f},{20,20.0f},{21,21.0f},{22,22.0f},{23,23.0f},{24,24.0f},{25,25.0f},{26,26.0f},{27,27.0f},{28,28.0f}}, profile_index); // dryCycle
  appliance.add_numeric_field(&numeric[2], 4, 2, 0, 16, 0.5f, 0.0f, {0x6D01,0x7D01}, {}, profile_index); // remainingResnTime
  appliance.add_numeric_field(&numeric[3], 6, 2, 0, 16, 1.0f, 0.0f, {0x6D01,0x7D01}, {}, profile_index); // remainingCycleTime
  appliance.add_numeric_field(&numeric[4], 8, 2, 0, 16, 1.0f, 0.0f, {0x6D01,0x7D01}, {}, profile_index); // remainingDryTime
  appliance.add_numeric_field(&numeric[5], 10, 1, 0, 8, 1.0f, 0.0f, {0x6D01,0x7D01}, {{1,1.0f},{2,2.0f},{3,3.0f},{4,4.0f},{5,5.0f}}, profile_index); // dryLevel
  appliance.add_numeric_field(&numeric[6], 11, 1, 0, 8, 1.0f, 0.0f, {0x6D01,0x7D01}, {{0,1.0f},{1,2.0f},{2,3.0f},{3,4.0f}}, profile_index); // tempLevel
  appliance.add_numeric_field(&numeric[7], 12, 1, 0, 8, 0.5f, 0.0f, {0x6D01,0x7D01}, {}, profile_index); // remainingWrinkleFreeTime
  appliance.add_numeric_field(&numeric[8], 13, 1, 0, 8, 1.0f, 0.0f, {0x6D01,0x7D01}, {{0,0.0f},{1,1.0f},{2,2.0f},{3,3.0f}}, profile_index); // dryRemind
  appliance.add_numeric_field(&numeric[9], 15, 1, 0, 8, 1.0f, 0.0f, {0x6D01,0x7D01}, {{0,1.0f},{1,2.0f},{2,3.0f}}, profile_index); // screenBrightnessLevel
  appliance.add_numeric_field(&numeric[10], 16, 1, 0, 8, 1.0f, 0.0f, {0x6D01,0x7D01}, {{1,1.0f},{2,2.0f},{3,3.0f},{4,4.0f}}, profile_index); // dryCycleState
  appliance.add_numeric_field(&numeric[11], 17, 1, 0, 8, 1.0f, 0.0f, {0x6D01,0x7D01}, {{0,0.0f},{1,1.0f},{2,2.0f},{3,3.0f},{4,4.0f},{5,5.0f},{6,6.0f}}, profile_index); // dryPhase
  appliance.add_numeric_field(&numeric[12], 18, 2, 0, 16, 1.0f, 0.0f, {0x6D01,0x7D01}, {}, profile_index); // remainingStandbyTime
  appliance.add_numeric_field(&numeric[13], 21, 1, 0, 8, 1.0f, 0.0f, {0x6D01,0x7D01}, {}, profile_index); // wifiSignal
  appliance.add_numeric_field(&numeric[14], 24, 2, 0, 16, 1.0f, 0.0f, {0x6D01,0x7D01}, {}, profile_index); // humidityADValue
  appliance.add_numeric_field(&numeric[15], 26, 1, 0, 8, 1.0f, 0.0f, {0x6D01,0x7D01}, {}, profile_index); // outputTemperature
  appliance.add_numeric_field(&numeric[16], 27, 1, 0, 8, 1.0f, 0.0f, {0x6D01,0x7D01}, {}, profile_index); // inputTemperature
  appliance.add_numeric_field(&numeric[17], 28, 1, 0, 8, 1.0f, 0.0f, {0x6D01,0x7D01}, {}, profile_index); // ntc2
  appliance.add_numeric_field(&numeric[18], 29, 1, 0, 8, 1.0f, 0.0f, {0x6D01,0x7D01}, {}, profile_index); // ntc3
  appliance.add_numeric_field(&numeric[19], 30, 2, 0, 16, 0.01f, 0.0f, {0x6D01,0x7D01}, {}, profile_index); // currentElectricityUsed
  appliance.add_numeric_field(&numeric[20], 32, 2, 0, 16, 1.0f, 0.0f, {0x6D01,0x7D01}, {}, profile_index); // totalDryCycle
  appliance.add_numeric_field(&numeric[21], 34, 4, 0, 32, 0.01f, 0.0f, {0x6D01,0x7D01}, {}, profile_index); // totalElectricityUsed
  appliance.add_numeric_field(&numeric[22], 38, 4, 0, 32, 1.0f, 0.0f, {0x6D01,0x7D01}, {}, profile_index); // motorTotalRunTime
  appliance.add_numeric_field(&numeric[23], 42, 4, 0, 32, 1.0f, 0.0f, {0x6D01,0x7D01}, {}, profile_index); // heaterTotalRunTime
  appliance.add_numeric_field(&numeric[24], 46, 2, 0, 16, 1.0f, 0.0f, {0x6D01,0x7D01}, {}, profile_index); // swVersionWP
  appliance.add_numeric_field(&numeric[25], 48, 3, 0, 24, 1.0f, 0.0f, {0x6D01,0x7D01}, {}, profile_index); // swVersionUI
  appliance.add_numeric_field(&numeric[26], 51, 1, 0, 8, 1.0f, 0.0f, {0x6D01,0x7D01}, {}, profile_index); // dataBackup2
  appliance.add_numeric_field(&numeric[27], 52, 2, 0, 16, 1.0f, 0.0f, {0x6D01,0x7D01}, {}, profile_index); // swVersionPCB
  appliance.add_binary_field(&binary[0], 0, 1, 0, false, {0x6D01,0x7D01}, profile_index); // pauseOvertime
  appliance.add_binary_field(&binary[1], 1, 1, 7, false, {0x6D01,0x7D01}, profile_index); // userPrompts
  appliance.add_binary_field(&binary[2], 1, 1, 6, false, {0x6D01,0x7D01}, profile_index); // cycleInformation
  appliance.add_binary_field(&binary[3], 1, 1, 5, false, {0x6D01,0x7D01}, profile_index); // localChange
  appliance.add_binary_field(&binary[4], 1, 1, 4, true, {0x6D01,0x7D01}, profile_index); // drumLightStatus
  appliance.add_binary_field(&binary[5], 1, 1, 3, false, {0x6D01,0x7D01}, profile_index); // remoteCtrValid
  appliance.add_binary_field(&binary[6], 1, 1, 2, false, {0x6D01,0x7D01}, profile_index); // childLockStatus
  appliance.add_binary_field(&binary[7], 1, 1, 0, false, {0x6D01,0x7D01}, profile_index); // onOffStatus
  appliance.add_binary_field(&binary[8], 3, 1, 3, false, {0x6D01,0x7D01}, profile_index); // doorStatus
  appliance.add_binary_field(&binary[9], 3, 1, 2, false, {0x6D01,0x7D01}, profile_index); // cdFilterCleanFlag
  appliance.add_binary_field(&binary[10], 3, 1, 1, false, {0x6D01,0x7D01}, profile_index); // rolFilterCleanFlag
  appliance.add_binary_field(&binary[11], 3, 1, 0, false, {0x6D01,0x7D01}, profile_index); // forceCoolFlag
  appliance.add_binary_field(&binary[12], 14, 1, 0, false, {0x6D01,0x7D01}, profile_index); // buzzerDisabled
  appliance.add_binary_field(&binary[13], 20, 1, 1, false, {0x6D01,0x7D01}, profile_index); // standbyTimeExtended
  appliance.add_binary_field(&binary[14], 20, 1, 0, false, {0x6D01,0x7D01}, profile_index); // forceDelete
  appliance.add_binary_field(&binary[15], 23, 1, 6, false, {0x6D01,0x7D01}, profile_index); // doorSwitchStatus
  appliance.add_binary_field(&binary[16], 23, 1, 5, false, {0x6D01,0x7D01}, profile_index); // waterSensorStatus
  appliance.add_binary_field(&binary[17], 23, 1, 4, false, {0x6D01,0x7D01}, profile_index); // lightStatus
  appliance.add_binary_field(&binary[18], 23, 1, 3, false, {0x6D01,0x7D01}, profile_index); // pumpStatus
  appliance.add_binary_field(&binary[19], 23, 1, 2, false, {0x6D01,0x7D01}, profile_index); // fanStatus
  appliance.add_binary_field(&binary[20], 23, 1, 1, false, {0x6D01,0x7D01}, profile_index); // motorStatus
  appliance.add_binary_field(&binary[21], 23, 1, 0, false, {0x6D01,0x7D01}, profile_index); // compressorStatus
}
static const std::array<float, NUMERIC_COUNT> EXPECTED_NUMERIC = {2.0f,28.0f,3.5f,4660.0f,123.0f,4.0f,3.0f,2.5f,0.0f,2.0f,3.0f,5.0f,45.0f,63.0f,4660.0f,37.0f,37.0f,37.0f,37.0f,12.34f,678.0f,190887.43f,2309737967.0f,270544960.0f,1800.0f,10597059.0f,10.0f,2314.0f};
static const std::array<size_t, NUMERIC_COUNT> MINIMUM_NUMERIC = {2,3,6,8,10,11,12,13,14,16,17,18,20,22,26,27,28,29,30,32,34,38,42,46,48,51,52,54};
static const std::array<bool, BINARY_COUNT> EXPECTED_BINARY = {false,true,false,true,false,true,false,false,false,true,false,true,true,false,true,true,false,true,false,true,false,true};
static const std::array<size_t, BINARY_COUNT> MINIMUM_BINARY = {1,2,2,2,2,2,2,2,4,4,4,4,15,21,21,24,24,24,24,24,24,24};
static constexpr size_t DRY_CYCLE_INDEX = 1;
static constexpr size_t LIGHT_INDEX = 4;

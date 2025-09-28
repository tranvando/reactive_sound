#include <Arduino.h>
#include <driver/i2s.h>
#include <Adafruit_NeoPixel.h>

#define LED_PIN     1
#define ROWS        8
#define COLS        8
#define NUM_LEDS    (ROWS * COLS)

#define I2S_WS      2
#define I2S_SD      4
#define I2S_SCK     3

Adafruit_NeoPixel strip(NUM_LEDS, LED_PIN, NEO_GRB + NEO_KHZ800);

// Độ sáng tổng thể
uint8_t globalBrightness = 4;

// Gradient màu config
uint32_t colorLow  = strip.Color(0, 255, 0);   // Xanh
uint32_t colorMid  = strip.Color(255, 255, 0); // Vàng
uint32_t colorHigh = strip.Color(255, 0, 0);   // Đỏ

// Peak LED config
// uint8_t peakBrightness = 7; // 0 = tắt, 255 = đầy
// uint32_t peakColor = strip.Color(peakBrightness, peakBrightness, peakBrightness);
// uint32_t peakColor = strip.Color(255, 105, 180);

uint8_t peakBrightness = 4; // 0-255
uint8_t peakR = 255;
uint8_t peakG = 255;
uint8_t peakB = 255;

// Tính màu peak dựa trên độ sáng
uint32_t peakColor = strip.Color(
    peakR * peakBrightness / 255,
    peakG * peakBrightness / 255,
    peakB * peakBrightness / 255
);
 
// Lưu mức âm thanh cột
float colLevels[COLS] = {0};
float colBuffer[COLS] = {0};
float colPeak[COLS] = {0};

// Ngưỡng lọc tiếng ồn
const float threshold = 10.0; //20.0
const float maxLevel = 400.0; //500.0

void setupI2SMic() {
  const i2s_config_t i2s_config = {
    .mode = i2s_mode_t(I2S_MODE_MASTER | I2S_MODE_RX),
    .sample_rate = 16000,
    .bits_per_sample = I2S_BITS_PER_SAMPLE_32BIT,
    .channel_format = I2S_CHANNEL_FMT_ONLY_LEFT,
    .communication_format = i2s_comm_format_t(I2S_COMM_FORMAT_I2S),
    .intr_alloc_flags = 0,
    .dma_buf_count = 4,
    .dma_buf_len = 256
  };

  const i2s_pin_config_t pin_config = {
    .bck_io_num = I2S_SCK,
    .ws_io_num = I2S_WS,
    .data_out_num = I2S_PIN_NO_CHANGE,
    .data_in_num = I2S_SD
  };

  i2s_driver_install(I2S_NUM_0, &i2s_config, 0, NULL);
  i2s_set_pin(I2S_NUM_0, &pin_config);
}

void setup() {
  Serial.begin(115200);
  strip.begin();
  strip.show();
  setupI2SMic();
}

// Fade LED mềm theo tỷ lệ
void fadeLEDs(float factor = 0.92) {
  for (int i = 0; i < NUM_LEDS; i++) {
    uint32_t c = strip.getPixelColor(i);
    uint8_t r = ((c >> 16) & 0xFF) * factor;
    uint8_t g = ((c >> 8) & 0xFF) * factor;
    uint8_t b = (c & 0xFF) * factor;
    strip.setPixelColor(i, strip.Color(r, g, b));
  }
}

// Blend 2 màu
uint32_t blendColor(uint32_t c1, uint32_t c2, float t) {
  uint8_t r1 = (c1 >> 16) & 0xFF, g1 = (c1 >> 8) & 0xFF, b1 = c1 & 0xFF;
  uint8_t r2 = (c2 >> 16) & 0xFF, g2 = (c2 >> 8) & 0xFF, b2 = c2 & 0xFF;
  uint8_t r = r1 + (r2 - r1) * t;
  uint8_t g = g1 + (g2 - g1) * t;
  uint8_t b = b1 + (b2 - b1) * t;
  r = r * globalBrightness / 255;
  g = g * globalBrightness / 255;
  b = b * globalBrightness / 255;
  return strip.Color(r, g, b);
}

// Màu cho từng row theo gradient
uint32_t getColorForRow(int row) {
  float ratio = (float)row / (ROWS - 1);
  if (ratio < 0.5) return blendColor(colorLow, colorMid, ratio * 2);
  else return blendColor(colorMid, colorHigh, (ratio - 0.5) * 2);
}

void loop() {
  int32_t samples[256];
  size_t bytes_read;
  i2s_read(I2S_NUM_0, (void*)samples, sizeof(samples), &bytes_read, portMAX_DELAY);

  int samplesPerCol = (bytes_read / sizeof(int32_t)) / COLS;

  // Fade LED mềm
  fadeLEDs(0.92);

  // Tính level cột từ âm thanh
  for (int col = 0; col < COLS; col++) {
    long sum = 0;
    for (int i = 0; i < samplesPerCol; i++)
      sum += abs(samples[col * samplesPerCol + i]) >> 14;
    int level = sum / samplesPerCol;

    // EMA cột
    colLevels[col] = colLevels[col] * 0.6 + level * 0.4;

    // Peak để tạo điểm nhấn
    if (colLevels[col] > colPeak[col])
      colPeak[col] = colLevels[col];
    else
      colPeak[col] *= 0.95; // giảm dần
  }

  // Sóng lượn lan rộng nhiều cột (±2 cột)
  for (int col = 0; col < COLS; col++) {
    float sum = 0;
    int count = 0;
    for (int offset = -2; offset <= 2; offset++) {
      int idx = col + offset;
      if (idx >= 0 && idx < COLS) {
        sum += colLevels[idx];
        count++;
      }
    }
    colBuffer[col] = sum / count;
  }

  // Vẽ LED
  for (int col = 0; col < COLS; col++) {
    int rows_on = map(colBuffer[col] - threshold, 0, maxLevel, 0, ROWS);
    rows_on = constrain(rows_on, 0, ROWS);

    int peak_row = map(colPeak[col] - threshold, 0, maxLevel, 0, ROWS);
    peak_row = constrain(peak_row, 0, ROWS);

    for (int row = 0; row < rows_on; row++) {
      int led_index = row * COLS + col;
      float color_offset = (colBuffer[col] / maxLevel) * 0.5;
      strip.setPixelColor(led_index,
        getColorForRow(min(ROWS - 1, row + int(color_offset * ROWS))));
    }

    // Vẽ peak LED với màu và độ sáng configurable
    if (peak_row > 0) {
      int led_index = (peak_row - 1) * COLS + col;
      strip.setPixelColor(led_index, peakColor);
    }
  }

  strip.show();
}



// #include <Arduino.h>
// #include <driver/i2s.h>
// #include <Adafruit_NeoPixel.h>

// #define LED_PIN     8
// #define ROWS        8
// #define COLS        8
// #define NUM_LEDS    (ROWS * COLS)

// #define I2S_WS      3
// #define I2S_SD      4
// #define I2S_SCK     2

// Adafruit_NeoPixel strip(NUM_LEDS, LED_PIN, NEO_GRB + NEO_KHZ800);

// // Độ sáng tổng thể
// uint8_t globalBrightness = 5;

// // Gradient màu config cho LED bình thường
// uint32_t colorLow  = strip.Color(0, 255, 0);   // Xanh
// uint32_t colorMid  = strip.Color(255, 255, 0); // Vàng
// uint32_t colorHigh = strip.Color(255, 0, 0);   // Đỏ

// // Peak LED config
// uint8_t peakBrightness = 5; // 0-255
// uint8_t peakR = 255;
// uint8_t peakG = 255;
// uint8_t peakB = 255;

// // Peak LED rơi chậm hơn
// float fallSpeedPeak = 0.96; // càng gần 1 thì rơi càng chậm
// float riseSpeedPeak = 0.4;  // tốc độ tăng nhanh khi nhạc lên

// // Tính màu peak dựa trên độ sáng
// uint32_t peakColor = strip.Color(
//     peakR * peakBrightness / 255,
//     peakG * peakBrightness / 255,
//     peakB * peakBrightness / 255
// );

// // Lưu mức âm thanh cột
// float colLevels[COLS] = {0}; // LED bình thường
// float colBuffer[COLS] = {0}; // để tạo sóng lượn
// float colPeak[COLS] = {0};   // Peak LED

// // Ngưỡng lọc tiếng ồn
// const float threshold = 10.0;   // giảm để nhạy hơn
// const float maxLevel = 300.0;  // giảm maxLevel để dễ đạt full LED

// void setupI2SMic() {
//   const i2s_config_t i2s_config = {
//     .mode = i2s_mode_t(I2S_MODE_MASTER | I2S_MODE_RX),
//     .sample_rate = 16000,
//     .bits_per_sample = I2S_BITS_PER_SAMPLE_32BIT,
//     .channel_format = I2S_CHANNEL_FMT_ONLY_LEFT,
//     .communication_format = i2s_comm_format_t(I2S_COMM_FORMAT_I2S),
//     .intr_alloc_flags = 0,
//     .dma_buf_count = 4,
//     .dma_buf_len = 256
//   };

//   const i2s_pin_config_t pin_config = {
//     .bck_io_num = I2S_SCK,
//     .ws_io_num = I2S_WS,
//     .data_out_num = I2S_PIN_NO_CHANGE,
//     .data_in_num = I2S_SD
//   };

//   i2s_driver_install(I2S_NUM_0, &i2s_config, 0, NULL);
//   i2s_set_pin(I2S_NUM_0, &pin_config);
// }

// void setup() {
//   Serial.begin(115200);
//   strip.begin();
//   strip.show();
//   setupI2SMic();
// }

// // Fade LED mềm theo tỷ lệ
// void fadeLEDs(float factor = 0.92) {
//   for (int i = 0; i < NUM_LEDS; i++) {
//     uint32_t c = strip.getPixelColor(i);
//     uint8_t r = ((c >> 16) & 0xFF) * factor;
//     uint8_t g = ((c >> 8) & 0xFF) * factor;
//     uint8_t b = (c & 0xFF) * factor;
//     strip.setPixelColor(i, strip.Color(r, g, b));
//   }
// }

// // Blend 2 màu
// uint32_t blendColor(uint32_t c1, uint32_t c2, float t) {
//   uint8_t r1 = (c1 >> 16) & 0xFF, g1 = (c1 >> 8) & 0xFF, b1 = c1 & 0xFF;
//   uint8_t r2 = (c2 >> 16) & 0xFF, g2 = (c2 >> 8) & 0xFF, b2 = c2 & 0xFF;
//   uint8_t r = r1 + (r2 - r1) * t;
//   uint8_t g = g1 + (g2 - g1) * t;
//   uint8_t b = b1 + (b2 - b1) * t;
//   r = r * globalBrightness / 255;
//   g = g * globalBrightness / 255;
//   b = b * globalBrightness / 255;
//   return strip.Color(r, g, b);
// }

// // Màu cho từng row theo gradient
// uint32_t getColorForRow(int row) {
//   float ratio = (float)row / (ROWS - 1);
//   if (ratio < 0.5) return blendColor(colorLow, colorMid, ratio * 2);
//   else return blendColor(colorMid, colorHigh, (ratio - 0.5) * 2);
// }

// void loop() {
//   int32_t samples[256];
//   size_t bytes_read;
//   i2s_read(I2S_NUM_0, (void*)samples, sizeof(samples), &bytes_read, portMAX_DELAY);

//   int samplesPerCol = (bytes_read / sizeof(int32_t)) / COLS;

//   // Fade LED mềm
//   fadeLEDs(0.92);

//   // Tính level cột từ âm thanh
//   for (int col = 0; col < COLS; col++) {
//     long sum = 0;
//     for (int i = 0; i < samplesPerCol; i++)
//       sum += abs(samples[col * samplesPerCol + i]) >> 14;
//     int level = sum / samplesPerCol;

//     // EMA cột tăng nhanh để nhạy
//     colLevels[col] = colLevels[col] * 0.5 + level * 0.5;

//     // Peak LED tăng nhanh và rơi chậm
//     if (colLevels[col] > colPeak[col])
//       colPeak[col] = colPeak[col] * (1 - riseSpeedPeak) + colLevels[col] * riseSpeedPeak;
//     else
//       colPeak[col] *= fallSpeedPeak; // rơi chậm hơn
//   }

//   // Sóng lượn lan rộng nhiều cột (±2 cột)
//   for (int col = 0; col < COLS; col++) {
//     float sum = 0;
//     int count = 0;
//     for (int offset = -2; offset <= 2; offset++) {
//       int idx = col + offset;
//       if (idx >= 0 && idx < COLS) {
//         sum += colLevels[idx];
//         count++;
//       }
//     }
//     colBuffer[col] = sum / count;
//   }

//   // Vẽ LED
//   for (int col = 0; col < COLS; col++) {
//     int rows_on = map(colBuffer[col] - threshold, 0, maxLevel, 0, ROWS);
//     rows_on = constrain(rows_on, 0, ROWS);

//     int peak_row = map(colPeak[col] - threshold, 0, maxLevel, 0, ROWS);
//     peak_row = constrain(peak_row, 0, ROWS);

//     for (int row = 0; row < rows_on; row++) {
//       int led_index = row * COLS + col;
//       float color_offset = (colBuffer[col] / maxLevel) * 0.5;
//       strip.setPixelColor(led_index,
//         getColorForRow(min(ROWS - 1, row + int(color_offset * ROWS))));
//     }

//     // Vẽ peak LED với màu trắng (rơi chậm)
//     if (peak_row > 0) {
//       int led_index = (peak_row - 1) * COLS + col;
//       strip.setPixelColor(led_index, peakColor);
//     }
//   }

//   strip.show();
// }

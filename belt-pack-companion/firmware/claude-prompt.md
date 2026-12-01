I'm building an open source wireless comunications system designed for use in live event production.
I'm calling it LibreCom. Anyway, I just got the first batch of boards from manufacturing. These are designed to just connect to a Heltec v3 which has the esp32 and sx1262 already on board.

So I need you to help me write some firmware to prove that this board works, and we can do everything we need.

For the first test, I just want to turn this into a digital walkie talkie system using the FSK radio. So when a user presses the ptt button, they start outputting audio, and we'll start this as just uncompressed 8kHz sample rate audio stream.

That's all I want. No more than that. Maybe some status and other information on the oled display on the heltec v3. but only if that's easy. I just want to prove that the hardware works and then be able to test range.

The board that I designed is quite simple. It has a TLV320AIC3204 chip with I2S connected to the ESP32 as well as I2C. A TRRS jack is connected for headphones with the mic connected to IN1_L and headphones on HPL and HPR.



# ESP32 Pin Connections
| ESP32 Pin | Connection | | ESP32 Pin | Connection |
| --- | --- |-| --- | --- |
| 7 | SD Detect | | 19 | Button 1 |
| 6 | I2C SCL | | 20 | Button 2 |
| 5 | I2C SDA | | 21 | (OLED Reset) |
| 4 | I2S SPK Data | | 26 | PTT Button |
| 3 |  | | 48 | SD DAT3 |
| 2 | I2S WCLK | | 47 | SD DAT2 |
| 1 | (Battery ADC) | | 33 | CODEC Reset |
| 38 | I2S BCLK | | 34 | I2S MIC Data |
| 39 | SD CLK | | 35 | (Heltec White LED) |
| 40 | SD CMD  | | 36 | (Vext Control) |
| 41 | SD DAT0 | | 0 | (Boot button) |
| 42 | SD DAT1 | | RST | (Reset) |
| 45 | Red LED | | 43 | (UART TX) |
| 46 | Green LED | | 44 | (UART RX) |
| 37 | (Battery ADC Enable) | |  |  |

#include "Onboard.h"
#include "Board.h"

#if NIDMI_BOARD_AMYBOARD
#include "CvIo.h"
#include "../audio/I2sOut.h"
#include "../audio/AudioIn.h"
#include "../midi/DinMidi.h"
#endif

namespace Onboard {

#if NIDMI_BOARD_AMYBOARD
String json() {
  auto yes = [](bool b) { return b ? "true" : "false"; };
  String j = "[";
  /* The I2C master bus: opened by the board at boot (the PCM9211), shared by everything on
   * it, the front Grove port included. A declared I2C component joins it, never moves it. */
  j += "{\"id\":\"i2c\",\"bus\":\"i2c\",\"pins\":{\"sda\":" + String(Board::CODEC_I2C_SDA)
     + ",\"scl\":" + String(Board::CODEC_I2C_SCL) + "},\"hz\":400000,\"grove\":true"
     + ",\"addrs\":[" + String(Board::PCM9211_ADDR) + "," + String(Board::ADS1015_ADDR)
     + "," + String(Board::GP8413_ADDR) + "]}";
  j += ",{\"id\":\"codec\",\"chip\":\"PCM9211\",\"bus\":\"i2c\",\"addr\":" + String(Board::PCM9211_ADDR)
     + ",\"present\":" + yes(I2sOut::codecPresent())
     + ",\"pins\":{\"mclk\":" + String(Board::I2S_MCLK) + ",\"bck\":" + String(Board::I2S_BCLK)
     + ",\"lrck\":" + String(Board::I2S_LRCK) + ",\"in\":" + String(Board::I2S_DIN) + "}"
     + ",\"rate\":" + String(I2sOut::sampleRate()) + "}";
  j += ",{\"id\":\"dac\",\"chip\":\"PCM5101\",\"bus\":\"audio\",\"pins\":{\"dout\":" + String(Board::I2S_DOUT) + "}}";
  j += ",{\"id\":\"audio_in\",\"chip\":\"PCM9211\",\"bus\":\"audio\",\"pins\":{\"in\":" + String(Board::I2S_DIN)
     + "},\"open\":" + yes(AudioIn::present()) + ",\"wanted\":" + yes(AudioIn::wanted()) + "}";
  j += ",{\"id\":\"cv_in\",\"chip\":\"ADS1015\",\"bus\":\"i2c\",\"addr\":" + String(Board::ADS1015_ADDR)
     + ",\"present\":" + yes(CvIo::inputsPresent()) + ",\"names\":[\"sys.cv1\",\"sys.cv2\"]}";
  j += ",{\"id\":\"cv_out\",\"chip\":\"GP8413\",\"bus\":\"i2c\",\"addr\":" + String(Board::GP8413_ADDR)
     + ",\"present\":" + yes(CvIo::outputsPresent()) + ",\"names\":[\"sys.cvout1\",\"sys.cvout2\"]}";
  j += ",{\"id\":\"midi_trs\",\"bus\":\"midi\",\"present\":" + String(yes(DinMidi::present()))
     + ",\"pins\":{\"in\":" + String(Board::MIDI_IN) + ",\"out_a\":" + String(Board::MIDI_OUT_A)
     + ",\"out_b\":" + String(Board::MIDI_OUT_B) + "},\"type\":\"" + String(DinMidi::type()) + "\"}";
  j += "]";
  return j;
}
#else
String json() { return "[]"; }
#endif

}  // namespace Onboard

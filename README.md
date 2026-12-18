# Basit Load Cell Terazi (Arduino Nano + HX711)

Arduino Nano, HX711 yükselteç modülü ve bir load cell (yük hücresi) ile yapılmış basit bir dijital terazi. Ölçülen ağırlık gram cinsinden Seri Monitör'e yazdırılır ve isteğe bağlı olarak bir ekranda gösterilir.

## Özellikler

- Ağırlığı gram cinsinden saniyede birkaç kez ölçer.
- 16x2 I2C LCD **veya** 0.96" I2C OLED (SSD1306, 128x64) ekranla çalışır. Hangi ekran takılıysa kendisi bulur.
- Ağırlık sabitlenince "Weight:", değişirken "Measuring..." yazar.
- Sıfır civarındaki küçük titreşimleri gizler ve boş teraziyi zamanla otomatik olarak sıfıra çeker.
- Kapasite aşılırsa "OVERLOAD!" uyarısı verir.
- Her ölçümde karttaki LED (pin 13) yanıp söner.

## Gerekli Malzemeler

- Arduino Nano
- HX711 load cell yükselteç modülü
- Load cell (şu an 1 kg, daha önce 5 kg kullanıldı)
- 16x2 I2C LCD veya 0.96" I2C OLED ekran (isteğe bağlı)
- Jumper kablolar

## Bağlantılar

| HX711 | Arduino Nano |
|-------|--------------|
| DT (DOUT) | D3 |
| SCK | D2 |
| VCC | 5V |
| GND | GND |

| Ekran (LCD veya OLED) | Arduino Nano |
|-----------------------|--------------|
| SDA | A4 |
| SCL | A5 |
| VCC | 5V |
| GND | GND |

Load cell kabloları HX711'in E+, E-, A+, A- girişlerine bağlanır. Bazı OLED modüllerinde pin sırası farklıdır (GND VCC SCL SDA), bu yüzden modülün üzerindeki yazılara göre bağlayın.

## Kütüphaneler

Arduino IDE'de **Araçlar > Kütüphaneleri Yönet** menüsünden şunları kurun:

- **HX711 Arduino Library** (Bogdan Necula)
- **LiquidCrystal I2C** (Frank de Brabander)
- **U8g2** (oliver)

Tek bir ekran kullansanız bile iki ekran kütüphanesini de kurun, yoksa kod derlenmez.

## Kullanım

1. `LoadCellScale/LoadCellScale.ino` dosyasını Arduino IDE ile açın.
2. Kart olarak Arduino Nano'yu seçip kodu yükleyin. Yükleme sırasında terazi **boş** olmalı, açılışta otomatik dara alınır.
3. Seri Monitör'ü **9600 baud** hızında açın.
4. Teraziye bir şey koyun, ağırlık ekranda ve Seri Monitör'de görünür.

Seri Monitör komutları:

| Komut | Görevi |
|-------|--------|
| `t` | Dara al (şu anki yükü sıfır kabul et) |
| `r` | Ham değeri yazdır (kalibrasyon için) |

## Kalibrasyon

Kalibrasyon bir kere yapılır, sonra bulunan sayı koda yazılır.

1. Kodu terazi boşken yükleyin.
2. Ağırlığını bildiğiniz bir cisim koyun (ör. 200-500 g, hücrenin kapasitesinin altında).
3. Ekrandaki değeri okuyun ve yeni faktörü hesaplayın:

   ```
   yeni CALIBRATION_FACTOR = CALIBRATION_FACTOR * gösterilen_gram / gerçek_gram
   ```

   Örnek: faktör 420.0, 500 g'lık cisim 1000 g görünüyor → 420.0 × 1000 / 500 = 840.0

4. Yeni değeri koddaki `CALIBRATION_FACTOR` satırına yazıp tekrar yükleyin.

Ağırlık eksi çıkıyorsa faktörün işaretini değiştirin (veya HX711'deki A+ ve A- kablolarını yer değiştirin). Şu anki kodda faktör `-1004.0`, çünkü hücre ters monte edilmiş.

**Load cell değiştirirseniz** koddaki iki değeri birlikte güncelleyin: `LOAD_CELL_CAPACITY_G` (1 kg için 1000, 5 kg için 5000) ve `CALIBRATION_FACTOR`.

## Sorun Giderme

- **"HX711 not found"**: DT/SCK kablolarını ve beslemeyi kontrol edin.
- **"No screen found"**: SDA→A4, SCL→A5, 5V ve GND bağlantılarını kontrol edin. Gerekirse bir I2C tarayıcı kodu ile ekranın adresini bulun (LCD genelde 0x27 veya 0x3F, OLED genelde 0x3C).
- **LCD'nin ışığı yanıyor ama yazı yok**: arkadaki mavi kontrast potunu çevirin.
- **OLED'de bozuk veya kaymış görüntü**: modülünüz SH1106 çipli olabilir. Koddaki `U8X8_SSD1306_128X64_NONAME_HW_I2C` ifadesini `U8X8_SH1106_128X64_NONAME_HW_I2C` ile değiştirin.
- **Ekranda "Invalid scale position"**: ağırlık eksi okunuyor. Hücrenin yönünü veya kalibrasyon faktörünün işaretini kontrol edin.

## Lisans

MIT Lisansı. Ayrıntılar için `LICENSE` dosyasına bakın.

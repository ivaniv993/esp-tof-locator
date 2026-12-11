# ESP ToF Locator

Локальне позиціювання без GNSS на платах **LILYGO T3S3 (ESP32-S3) з SX1280 2.4 ГГц + PA**.
Тег вимірює відстані до маяків вбудованим ранжувальним рушієм SX1280 (SS-TWR, час прольоту) і сам обчислює свої координати.

- **Маяки** (4 шт.): стоять у відомих точках і відповідають на ранжувальні запити.
- **Тег** (1 шт.): по черзі опитує маяки й розв'язує задачу мультилатерації.

## Прошивка

Найпростіше прошивати через сайт: **https://ivaniv993.github.io/esp-tof-locator/** (Chrome або Edge).
Подробиці й вирішення проблем: [docs/flashing.md](docs/flashing.md).

## Стан

| Етап | Зміст | Стан |
|---|---|---|
| M0 | Каркас, модулі, CI, сайт для прошивки, консоль | ✅ |
| M1 | Радіо (RadioLib), конфіг у NVS, маяк-Slave, тег міряє відстань до одного маяка | 🧪 код готовий, чекає [перевірки на залізі](docs/hardware-test.md) |
| M2 | Опитування 4 маяків, калібрування, налаштування маяків на сайті | — |
| M3 | 2D-позиція на тегу, OLED, процедура польового тесту | — |
| Далі | Корекція за FEI, перескоки каналами, HMAC/ротація адрес, EKF, Advanced Ranging | — |

## Структура

```
lib/         спільні модулі (див. docs/architecture.md)
src/beacon/  прошивка маяка (лише з'єднує модулі)
src/tag/     прошивка тега
test/        unit-тести модулів, що не залежать від заліза
web/         сайт: прошивка (ESP Web Tools) і консоль (Web Serial)
scripts/     версія прошивки, експорт образів, збірка сайту
docs/        документація
```

## Швидкий старт (M1)

Після прошивки, у консолі на сайті або в `pio device monitor`:

```
маяк:  set id 1      → save
тег:   set target 1  → save
```

Тег кожні 200 мс надсилає `{"type":"range","beacon":1,"m":...,"ok":true}`, на OLED видно останню відстань.
Усі налаштування: `get`, опис: [docs/architecture.md](docs/architecture.md#налаштування).

## Збірка локально

Потрібен [PlatformIO](https://platformio.org/install/cli).

```bash
pio test -e native          # unit-тести на ПК
pio run -e beacon -e tag    # обидві прошивки → dist/<env>/
pio run -e beacon -t upload # прошити підключену плату
pio device monitor          # консоль (115200)
python scripts/build_site.py && python -m http.server -d site 8000   # сайт локально
```

Web Serial працює лише через HTTPS або `localhost`, тому локальний сайт відкривайте як `http://localhost:8000`.

## Документація

- [docs/flashing.md](docs/flashing.md): прошивка, налаштування GitHub Pages, проблеми
- [docs/architecture.md](docs/architecture.md): модулі, налаштування, ранжування, серійний протокол, план
- [docs/hardware-test.md](docs/hardware-test.md): перевірка M1 на двох платах

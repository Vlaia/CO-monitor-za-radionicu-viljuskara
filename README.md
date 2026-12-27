# CO monitor za radionicu viljuškara

IoT projekat, RAF master.

Uređaj na bazi ESP32-S3 meri koncentraciju ugljen-monoksida (CO) u radionici za servis viljuškara i uključuje
zujalicu kada vrednost pređe prag. Merenja i događaji idu preko MQTT-a na backend, koji ih upisuje u
TimescaleDB. PIR senzor beleži pokret u radionici.

Projekat je nadogradnja repozitorijuma sa vežbi:
[home-security-esp32](https://gitlab.com/raf-iot/home-security-esp32) (firmver) i
[homesec-backend](https://gitlab.com/raf-iot/homesec-backend) (backend).

## Struktura

```
firmware/   ESP-IDF projekat (ESP32-S3, FreeRTOS)
  components/
    storage/       NVS: WiFi kredencijali, prag alarma, kalibracija senzora
    wifi_manager/  WiFi konekcija (kredencijali iz NVS-a)
    mqtt_link/     veza sa MQTT brokerom, Last Will za status
    services/      formiranje JSON poruka za teme
    mq7/           CO senzor: ADC sa kalibracijom, preračunavanje u ppm
    co_logic/      nivoi ok / upozorenje / alarm, pragovi sa histerezom
    pir/           PIR senzor preko prekida
    guard_logic/   režim čuvanja: kada pokret uključuje alarm
    buzzer/        zujalica (alarm i kratki signali)
    eink/          drajver za Waveshare 2.13" e-ink ekran (V4)
    display/       prikaz CO, alarma i greške senzora na ekranu
backend/    Spring Boot (homesec-backend): prijem sa MQTT-a, REST API i web panel;
            docker/ ima docker-compose za ceo server (backend, TimescaleDB, Mosquitto)
docs/       šema povezivanja
```

## Arhitektura

```
MQ-7 ─┐                         telemetrija               ┌─> TimescaleDB
PIR ──┼─> ESP32-S3 ──────────> Mosquitto ──────> backend ─┤
      │   (FreeRTOS)  <──────  (MQTT)   <──────           └─> REST API
zujalica <┘                    komande
```

FreeRTOS taskovi na uređaju:

| Task | Šta radi |
|---|---|
| `co_task` | merenje MQ-7 na svakih 5 s, provera praga, uključuje zujalicu |
| `pir_task` | prima promene sa PIR prekida, šalje događaj o pokretu; u režimu čuvanja uključuje alarm |
| `telemetry_task` | prima događaje iz reda i šalje ih na MQTT |
| `buzzer_task` | svira alarm ili kratke signale, ne blokira ostale taskove |
| `display_task` | osvežava e-ink ekran: promena nivoa odmah, primetna promena CO na najmanje 30 s; puno osvežavanje posle 5 parcijalnih |

## Režimi rada

| | Radno vreme | Čuvanje |
|---|---|---|
| Pokret | samo se beleži, bez zvuka | zujalica (brzi ritam) i alarm sa izvorom `pokret` |
| CO alarm | radi | radi isto, ima prednost nad alarmom za pokret |

Režim se bira na web panelu, a uređaj ga čuva u NVS-u, pa važi i posle nestanka struje. Posle uključenja
čuvanja pokret se ne računa 30 s, da bi se izašlo iz radionice. Alarm za pokret prestaje 30 s posle poslednjeg
pokreta ili prelaskom na radno vreme. Oba vremena se menjaju u menuconfig-u (**CO monitor - režim čuvanja**).

## MQTT teme

`<id>` je ID uređaja iz menuconfig-a (podrazumevano `radiona1`). `ts` je Unix vreme sa uređaja; izostaje
dok sat nije sinhronizovan, pa backend koristi vreme prijema.

| Tema | Smer | Kada | Primer poruke |
|---|---|---|---|
| `radiona/<id>/co` | uređaj → server | periodično (QoS 0) | `{"ppm":12.3,"mv":812,"ts":1731430000}` |
| `radiona/<id>/pokret` | uređaj → server | na događaj (QoS 1) | `{"motion":true,"ts":1731430000}` |
| `radiona/<id>/alarm` | uređaj → server | na događaj (QoS 1) | `{"source":"co","active":true,"ppm":120.4,"ts":1731430000}` |
| `radiona/<id>/status` | uređaj → server | na povezivanje, retained | `{"online":true,"fw":"0.1.0","ip":"192.168.1.50","mode":"radno","warn":35,"alarm":100}`; broker šalje `{"online":false}` kad uređaj nestane |
| `radiona/<id>/cmd/rezim` | server → uređaj | izbor na web panelu, retained | `radno` ili `cuvanje` |
| `radiona/<id>/cmd/prag` | server → uređaj | promena pragova, retained | `35/100` (upozorenje/alarm, 20 do 200 ppm) |
| `radiona/<id>/cmd/utisaj` | server → uređaj | utišavanje, nikad retained | `1` |

## Pokretanje

### 1. Server

Potreban je Docker. Iz foldera `backend/docker`:

```
docker compose up -d --build
```

Pokreće TimescaleDB (port 5432), Mosquitto (port 1883) i backend (port 9091). Web panel je na
<http://localhost:9091>: trenutna vrednost i nivo, utišavanje alarma, izbor režima i pragova, dnevni pregled,
grafikon za izabrani period, alarmi i pokreti. Tabele pravi backend pri prvom pokretanju,
a `sensor_telemetry` automatski pretvara u hypertable.

#### Telegram obaveštenja (nije obavezno)

Kad se CO alarm uključi i kad prestane, server šalje Telegram poruku. Token i chat id idu u fajl
`backend/docker/.env`, koji se ne kači na git (primer je `.env.example`):

1. U Telegramu preko **@BotFather** napraviti bota i poslati mu bilo koju poruku, jer bot ne sme da piše prvi.
2. `cp .env.example .env` i u `.env` upisati `TELEGRAM_BOT_TOKEN`.
3. Pročitati chat id i upisati ga kao `TELEGRAM_CHAT_ID`:
   `(. ./.env; curl -s "https://api.telegram.org/bot$TELEGRAM_BOT_TOKEN/getUpdates" | grep -o '"chat":{"id":[-0-9]*')`
4. `docker compose up -d --build`

Poruka se šalje iz posebne niti, najviše 3 pokušaja, pa spor Telegram ne zadržava prijem merenja.
Bez tokena server radi isto, samo ne šalje obaveštenja.

### 2. Backend bez Docker-a (za razvoj)

Potrebna je Java 17 ili novija. Prvo `docker compose stop backend`, pa iz foldera `backend`:

```
./mvnw clean package
java -jar target/homesec-0.0.1-SNAPSHOT.jar
```

Backend radi na portu 9091. Za Telegram obaveštenja promenljive `TELEGRAM_BOT_TOKEN` i `TELEGRAM_CHAT_ID` moraju da
budu postavljene u okruženju pre pokretanja. Pregled sačuvanih podataka:

- `GET /device/radiona1/stanje`: veza, poslednje merenje, da li je alarm uključen
- `PUT /device/radiona1/rezim` sa telom `{"mode":"cuvanje"}`: promena režima rada
- `PUT /device/radiona1/prag` sa telom `{"warnPpm":35,"alarmPpm":100}`: promena pragova (20 do 200 ppm)
- `POST /device/radiona1/utisaj`: utišava zujalicu dok alarm traje; 409 ako uređaj nije na mreži
- `GET /device/radiona1/co?minutes=60`: merenja CO
- `GET /device/radiona1/co/pregled?minutes=1440`: prosek i maksimum CO po intervalima (`time_bucket`)
- `GET /device/radiona1/co/dnevno?days=7`: maksimum, prosek i vreme iznad praga alarma po danima (najviše 31 dan)
- `GET /device/radiona1/pokret?hours=24`: pokreti
- `GET /device/radiona1/alarm?hours=24`: alarmi

### 3. Firmver

Potreban je ESP-IDF v6.1. Iz foldera `firmware`:

```
idf.py set-target esp32s3
idf.py menuconfig
```

U menuconfig-u podesiti:

- **Wi-Fi Manager Configuration**: SSID i lozinka. Upisuju se u NVS pri prvom pokretanju, posle toga se čitaju iz NVS-a.
- **CO monitor - uređaj**: adresa MQTT brokera, npr. `mqtt://192.168.1.100:1883` (IP računara na kom radi Docker).
- **CO monitor - pinovi** i **CO monitor - MQ-7 senzor**: po potrebi, vidi [docs/povezivanje.md](docs/povezivanje.md).

Zatim:

```
idf.py build
idf.py -p COM3 flash monitor
```

`sdkconfig` (gde završava WiFi lozinka) se ne kači na git; podrazumevana podešavanja su u `sdkconfig.defaults`.

> **Napomena:** ESP-IDF ne može da builduje projekat ako putanja sadrži slova kao što su š, ć, ž
> (GCC ne može da pročita fajlove iz build foldera). Repozitorijum treba klonirati u folder bez tih slova,
> ili build folder izmestiti: `idf.py -B C:\build\co-monitor build`.

## Šema povezivanja

Vidi [docs/povezivanje.md](docs/povezivanje.md).

## Status

**1. faza (prva kolokvijumska nedelja):**

- [x] ESP32-S3 + PIR + zujalica, WiFi kredencijali iz NVS-a, događaji preko MQTT-a
- [x] CO senzor MQ-7 i slanje izmerenih vrednosti na server
- [x] osnovni prag alarma za CO

**2. faza:**

- [x] e-ink displej, dva režima rada (radno vreme / čuvanje), pragovi sa histerezom
- [x] web panel i promena režima sa servera
- [x] komande sa servera: pragovi, utišavanje alarma
- [x] dnevni pregled zagađenja, notifikacije (Telegram)
- [ ] 3D štampana kutija i probni rad u radionici
- [ ] završna dokumentacija

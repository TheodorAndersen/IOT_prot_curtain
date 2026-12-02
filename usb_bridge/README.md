# USB bridge (USB/TTN debug switch)

When opted in, **`/debug` (Debug page)** shows a link switch: *USB cable* or *LoRaWAN (TTN)*. Both carry the exact same LoRaWAN payload bytes (FPort 1, see [assets/PROTOCOL_FINAL.md](../assets/PROTOCOL_FINAL.md)). Only the transport differs:

```
USB link:  app ─/api─▶ backend ─MQTT─▶ mosquitto ◀─wss://<DOMAIN>/mqtt─ mqtt_usb_bridge.py (PC) ─COM port "DL/UL <hex>"─▶ Pro Mini
TTN link:  app ─/api─▶ backend ─MQTT─▶ TTN eu1 ─▶ gateway ─LoRa─▶ RN2483 ─▶ Pro Mini
```

`mqtt_usb_bridge.py` runs on the PC the board is plugged into. It stands in for TTN on the USB link, follows the switch (tells the board `LINK U` or `LINK L`, which the board saves in EEPROM, and resends it every 3 s, up to 5 times, until the board answers `#R link usb|lora`: a command that arrives while the board is still starting after being plugged in, or during radio traffic, gets lost), and reports `online`/`offline` so `/debug` can show "Blind connected to the PC". On the TTN link it only powers the board and prints its log. It reopens the COM port by itself if the USB adapter drops out.

## Enable USB debugging on Docker / hosted server

By default `mosquitto` does **not** start and `DualTransport` is off (the switch is hidden from `/debug` and no MQTT broker runs). To opt in while debugging with a physical board:

1. Add to the server's `.env` (and set a strong password since `/mqtt` is exposed on port 443):
   ```dotenv
   COMPOSE_PROFILES=usb-debug
   USB_MQTT_HOST=mosquitto
   USB_MQTT_USERNAME=bridge
   USB_MQTT_PASSWORD=<strong-password>
   ```
2. Start or redeploy the stack (`docker compose up -d` locally or `.\deploy\gcp\scripts\06-deploy-app.ps1` on GCP).
3. Switch between **USB cable** and **LoRaWAN (TTN)** on the **`/debug`** page.

When finished debugging, remove `COMPOSE_PROFILES` and `USB_MQTT_HOST` from `.env` and redeploy (`--remove-orphans` stops `mosquitto`).

## Run it

```powershell
pip install -r usb_bridge/requirements.txt
python usb_bridge/mqtt_usb_bridge.py --server wss://<DOMAIN>/mqtt
```

It reads the repo's `.env` for `TTN_APPID`, `TTN_DEVID` (part of the MQTT topics, must match the backend's) and, if the server requires a login, `USB_MQTT_PASSWORD`. Put `BRIDGE_SERVER=wss://<DOMAIN>/mqtt` in `.env` to skip `--server`.

| Backend runs… | `--server` |
|---|---|
| on the server (docker-compose + `deploy/gcp`) | `wss://<DOMAIN>/mqtt` |
| in Docker on this PC (`docker compose up`) | `ws://127.0.0.1:8080/mqtt` |
| by hand (`uvicorn`) with Mosquitto installed locally (`USB_MQTT_HOST=127.0.0.1` in `.env`) | none: the default is `mqtt://USB_MQTT_HOST:USB_MQTT_PORT`, anonymous |

Other options: `--port COM4` (default: the first CP210x adapter), `--user`/`--password`, `--verbose` (also prints the once-a-second `#L` lines).

Only one program can open the COM port: close the Arduino Serial Monitor first. Opening the port resets the Pro Mini; on the LoRa link that means a new TTN join (about 10 s).

## Server side

`docker-compose.yml` has a `mosquitto` service (not published on the host). The backend reaches it at `mosquitto:1883`, and nginx forwards `/mqtt` (WebSocket) to it, so the bridge needs nothing but HTTPS on port 443. By default no login is needed; clients may only use the curtain's topics (`v3/#`, `curtain/#`), so the broker can't be used for anything else. To require a login, set `USB_MQTT_PASSWORD` (and optionally `USB_MQTT_USERNAME`, default `bridge`) in the server's `.env` and in the bridge PC's `.env`.

The active link is saved in the `backend_data` volume and starts as `LINK_DEFAULT` (default `ttn`).

## Good to know
- Switch to LoRaWAN while the bridge is connected: the board only learns the link over USB. After that it keeps it, also on battery.
- Run **one** backend per TTN device. Two backends on the same TTN app (e.g. the server and a PC) both receive every uplink and both send downlinks.
- Test hook: publish `BTN U`, `BTN D`, `BTN S` or `STATE` on `curtain/board-cmd` to press a virtual button on the board.

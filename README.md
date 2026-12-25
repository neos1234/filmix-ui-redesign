# Filmix for Tessera

[Описание и установка](PROJECT.md) · [Требования к JC4880P443](REQUIREMENTS.md) · [Проверка 0.1.19](docs/CHECK-0.1.19.md)

Search Filmix on a Tessera touch panel, choose a movie or an episode, and play it on a DLNA television or projector. The Home Assistant integration asks the add-on for the selected video URL. The add-on sends that URL to the renderer, which fetches the media directly from the video host.

> **Beta for the JC4880P443 portrait display (480 × 800).** Version 0.1.19 is present in the source. The [build review](docs/CHECK-0.1.19.md) lists C++ issues to resolve before installing it on a screen.

## Requirements

- Tessera with support for the plugin API declared in the [manifest](tessera-plugin.yaml) and a board profile matching your device.
- The Tessera Filmix add-on from this repository, running on Home Assistant OS with host networking.
- The custom Home Assistant integration in `custom_components/filmix_dlna`.
- A Filmix account configured in the add-on options.
- An API key configured in the add-on options.
- A TV or projector supporting DLNA AVTransport on the same LAN as Home Assistant.

## Set up

### 1. Install the Home Assistant add-on

Add `https://github.com/neos1234/filmix-ui-redesign` to the Home Assistant add-on store repositories. Install **Tessera Filmix DLNA**. Set the Filmix credentials and API key. Replace the sample `http_proxy` with a reachable HTTP proxy or clear it for direct access. The current direct playback path does not require `public_base_url`. Start the add-on.

### 2. Install the Home Assistant integration through HACS

1. Open **HACS → Integrations**.
2. Open the menu in the upper-right corner and choose **Custom repositories**.
3. Add `https://github.com/neos1234/filmix-ui-redesign` and select category **Integration**.
4. Find **Filmix DLNA** in HACS and install it.
5. Restart Home Assistant.

If HACS does not show the integration immediately, reload the HACS integrations list.

### 3. Configure the integration

1. Open **Settings → Devices & services → Add integration**.
2. Search for **Filmix DLNA**.
3. Enter the add-on URL (for example `http://<HA-LAN-address>:8099`) and the same API key configured in the add-on.

### 4. Install the Tessera plugin

In Tessera open **Plugins → Add with a link** and add `https://github.com/neos1234/filmix-ui-redesign`. Select the target screen and the Filmix plugin. Once the build issues are resolved, build and install the firmware, then add the Filmix tile to a page.

The API key is stored by Home Assistant in the integration config entry. It is not compiled into the screen firmware and is never sent to Filmix.

## Use

Tap the Filmix tile. Search with the Russian or English on-screen keyboard, choose a movie or series, cycle through voice translation, season/episode (for series), quality and discovered DLNA renderers, then tap Play. If no TV is found, tap the TV row to retry DLNA discovery. After playback starts, use the Pause, Resume and Stop rows on the screen. Choosing New Search clears the previous query. The integration calls the add-on through the local network. The add-on can use an HTTP proxy for Filmix requests. SSDP and UPnP control stay on the LAN. The renderer needs its own access to the video host.

## Privacy

The add-on uses the configured Filmix account for sign-in, search and source resolution. The integration keeps the add-on API key outside screen firmware. If entered in the web panel, the key is stored in the current tab’s session storage. The renderer receives the selected media URL without the Filmix session cookies. The add-on logs full video URLs at info, debug and trace levels. Remove sensitive URLs, API keys, passwords and cookies before sharing logs.

## Limitations

The display plugin includes movie and episode selection, DLNA discovery and transport controls. The web panel supports diagnostics, search and device discovery. Playback from the target panel still requires a successful firmware build and a test with a real renderer. See the [acceptance scenarios](REQUIREMENTS.md).

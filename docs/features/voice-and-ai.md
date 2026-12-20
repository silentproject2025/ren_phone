# Voice and AI

- [Wake word "Hei Nyx"](#wake-word-hei-nyx-ok)
- [AI Chat (Gemini)](#ai-chat-gemini)
- [Voice Memo](#voice-memo)

## Wake word "Hei Nyx" `OK`

The device listens continuously through the microphone. When the keyword is spoken, the device **vibrates, opens AI Chat and starts recording immediately**.

The default path (used without a Luckfox, or without `nyxww.bin`) is **not a neural network**. The user **records 4 samples** of the keyword themselves, and the device matches speech using classical techniques: MFCC (12 coefficients per frame) and DTW (tolerant of differences in speaking speed). All processing happens on the device without internet. The threshold is calibrated automatically and a *Sensitivity* slider is available.

The consequence is that the system recognises **the owner's own voice and pronunciation**, not just anyone saying the phrase, and accuracy drops in noisy rooms.

**Luckfox mode (`NYXWW_LFX_V1`, `OK`: tested on a device by the maintainer).** If the Luckfox has `nyxww.bin` in its served folder (the SD card), the phone sends
the microphone to the Luckfox in 80 ms blocks (`FS_WWFEED`, 2560 B) and the Luckfox runs an openWakeWord model (mel + embedding + a trained
head such as `hey_nyx.onnx`) in its own thread (`nyxww.c`, plain C, no libraries). The reply is immediate and carries the score of the previous
block, so the SPI link and the UI never wait for the model. The phone fires when the score stays above the *Sensitivity* limit for two blocks
(Ketat+ 0.85, Ketat 0.70, Sedang 0.55, Longgar 0.40, Longgar+ 0.28), with the same 2.5 s cooldown and the same action as the DTW path. The mode is
chosen automatically (the phone asks the Luckfox every 8 s while the feature is on); without `nyxww.bin` or with an old `splfsd` the DTW path
with 4 recordings is used as before. In this mode the score is 0..1 and **higher means more similar** (the opposite of DTW).
Make the file with `tools/nyxww/export_ww.py melspectrogram.onnx embedding_model.onnx hey_nyx.onnx nyxww.bin` (the two feature models are the
`v0.5.1` files of openWakeWord). NPU model (`NYXWW_MODEL_V1`): put `nyxww_emb_h24c.rknn` (from the *Build model NPU wake word* workflow) in the same folder as `nyxww.bin`; at boot the updater installs it as `nyxww_emb.rknn` (the old one is kept once as `nyxww_emb_asli.rknn`). If the NPU or its self-test fails, `nyxww.c` falls back to the CPU on its own. `nyxww_bench` on the Luckfox prints the real cost per 80 ms step. `-DWW_LFX_GAIN=<x>` (default 3) is the digital
gain applied to the INMP441 before sending. PC test: `NYXWW_BIN=nyxww.bin tests/nyxww/run.sh [file.wav]`. On a device the NPU path takes about 4 ms per 80 ms step and about 5% of the Luckfox core (the CPU alone needs about 70 ms and nearly all of it); how it works, everything that failed on the way and how to train a model are in the README section [Wake word on the NPU](../../README.md#wake-word-on-the-npu-from-100-cpu-to-5).

**Overlay + Gemini Live (`WW_LIVE_OVERLAY_V1`, untested on a device).** When the keyword is heard the phone no longer opens the AI Chat app. A panel slides up over whatever screen is open (orb, what you said, the answer); taps outside it still reach the screen below. The conversation runs on the Gemini Live WebSocket, and while the wake word is on, the phone keeps that connection standing by (re-opened by itself every 8 minutes or after a drop, with a growing pause after repeated failures), so there is no TLS handshake when you speak. The setup message declares one function, `phone_action`: when Gemini calls it, the same command queue that handles `@@CMD` runs the action (open app, timer, music, volume, brightness, Wi-Fi, ...) in the main loop at once and the `toolResponse` is sent straight back, so the action happens before the spoken reply ends. The same function also works inside the *Suara AI* app. Tap the panel: while listening = finish speaking, while thinking or speaking = cancel, when idle = ask again; the x closes it. It closes by itself 2.6 s after the turn ends. Without an API key or Wi-Fi the old path (AI Chat) is used. Costs: a standing connection uses some PSRAM and battery; the panel redraws the screen below it at about 14 fps while active. Build flags: `-DWW_LIVE_OVERLAY=0` restores the old behaviour, `-DVA_LIVE_TOOLS=0` removes phone control from Live, `-DVA_OV_WARM_MS=<ms>` changes the standby length.

## AI Chat (Gemini)

Question and answer with Gemini over HTTPS, with text input or voice dictation. Conversation memory is stored on the SD card (`ai_memory.txt`). Requires `gemini_key.txt` (see [Configuration](../configuration.md)).

**Voice commands `BETA`.** Gemini can control the phone: *open app*, *timer*, *music* (play, pause, continue, back, shuffle), *brightness*, *Home* and *back*. At the end of its reply, Gemini writes an `@@CMD {json}` line (at most 3); that line is stripped from the displayed text and executed by the main loop. Examples (spoken in Indonesian or English): "Hei Nyx, set a timer for 10 minutes", "open Music and shuffle". Actions only run while the phone is unlocked, and only from the action list above (there is no deleting files or powering off).

**Choosing a model (AI_MODEL_PICK_V1).** Tap the title at the top left (*AI Chat*, the status dot and the model name, with a small arrow) to open a list of models: 3.5 Flash-Lite (default), 3.5 Flash, 3.6 Flash, 3.7 Flash and 2.5 Flash. *Custom...* opens the keyboard so you can type any model ID your API key can use (for example `gemini-2.5-pro`); tap above the keyboard to save it. The choice is kept in NVS and survives a restart and *New*. It can't be changed while an answer is loading. Chess vs. AI keeps its own fixed model. Model names change often, so if an ID stops working, the error shows up as an `HTTP Error 404` message in the chat; pick another model or type a current ID.

**Web search (AI_SEARCH_V1).** AI Chat sends the Google Search tool with every question, so Gemini can look things up when it needs current facts. If your API key has no search quota for the chosen model (common on the free tier with 3.x models), the phone turns search off for 10 minutes and answers without it. Model 2.5 Flash is the safest choice. Chess does not use search; Suara AI has its own switch (see below).

**Screen layout (CHAT_UI_V2).** AI Chat is shown as a conversation: your questions are bubbles on the right, Gemini's answers bubbles on the left. The last 6 exchanges stay on screen while the phone is on (they are kept in PSRAM and are not saved; the Gemini memory on the SD card works as before). While Gemini works, a bubble with bouncing dots shows. A new answer opens at its first line; a down-arrow button jumps to the newest message. On an empty chat three suggestions can be tapped to send at once. *New* (was *Mem*) clears the SD memory and the on-screen history; the *API Key* pill shows a green or red dot and opens the key editor.

## Suara AI (Gemini Live, WebSocket) `BETA`

The *Suara AI* app talks to Gemini over a single WebSocket (WSS) connection to the Live API instead of REST calls. The microphone is streamed in 100 ms packets (16 kHz PCM) and the answer comes back as 24 kHz PCM that plays while it arrives; the server detects the end of speech. The WebSocket client is built into the firmware (no extra library) and uses the mbedTLS-in-PSRAM libraries. Tap the mic while listening to finish speaking, tap while answering to stop. *Auto* keeps the session open for a continuous conversation. With Output = Bluetooth and a TWS connected (AI_STREAM_V1), the answer is not played in separate pieces: the first `VA_BT_FIRST_MS` (700 ms) of audio is collected in PSRAM as a jitter buffer, then one open playback session is started in the music module and the rest of the answer is appended to it while it arrives, so the ESP32-CAM plays it as one continuous stream like a song (before, every ~1 s of audio was a separate session and each join left a short gap). When the answer ends the session is closed and the app waits until the CAM has finished playing. The buffer is at most 2 MB (about 43 s of answer); a longer answer is cut. If the Wi-Fi delivers audio slower than real time, the CAM plays silence until more arrives, so gaps can still happen on a weak connection. With the speaker (*Output: SPK*) nothing changed: PCM is written straight to I2S.

**Web search in Suara AI (VA_SEARCH_V1, `BETA`).** *Pilih suara > Model* has a *Pencarian internet* chip (default off). When on, Gemini can search Google while it answers (for example today's gold price). It needs search quota on your API key: on the free tier Live 3.x models may have none, and the server then closes the connection (code 1011). The phone says so, switches search off for that session and the next tap connects without it. The setting is kept in `/voiceai.cfg`.

**Voice and model picker (`VA_VOICE_PICK_V1`, `BETA`).** The chip with the voice name at the top right of *Suara AI* opens *Pilih suara*: tabs **Wanita**, **Pria** (the 30 built-in Gemini voices) and **Model** (Live model and TTS model chips). One voice is used for the Live conversation and for the spoken AI Chat answers. Models: Live `gemini-3.8-live`, `gemini-3.8-live-extended-thinking`, `gemini-3.1-flash-live-preview` (default), `gemini-2.5-flash-native-audio-preview-12-2025`; TTS `gemini-3.8-flash-tts`, `gemini-3.8-flash-lite-tts`, `gemini-3.1-flash-tts-preview` (default). Stored in NVS `voiceai`. If a model no longer exists on Google's side, the screen shows a connection error (for example *Live gagal (HTTP 404)*); pick another chip. Not yet tested on a device.

Build flags: `-DVA_USE_WS=0` goes back to the old REST flow; `-DVA_LIVE_MODEL=\"model-id\"` changes the Live model (default `gemini-3.1-flash-live-preview`); `-DVA_BT_FIRST_MS=<ms>` sets the TWS start buffer (default 700; larger = starts later but survives a jittery Wi-Fi better). `VA_BT_CHUNK_MS` is no longer used. The TWS streaming change is not yet compiled or tested on a device.

## Voice Memo

Records through the INMP441 microphone into a WAV file in `/memo`, which is then played through the Music BT path.

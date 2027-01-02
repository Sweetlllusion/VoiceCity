#!/usr/bin/env python3
"""A speech server for Voice City that runs LuxTTS (https://github.com/ysharma3501/LuxTTS) and speaks the same
text-to-speech protocol as audio.cpp's /v1/audio/speech, so the mod talks to it exactly as it talks to the omni model.

It listens on 127.0.0.1 only (this PC) and answers:
  GET  /health              {"ok": true, ...} once the model is loaded
  GET  /v1/audio/voices     {"voices": []}: no named voices, the reference recording is sent with each request
  POST /v1/audio/speech     {"input": "...", "voice_ref": {"type": "base64", "data": "<wav>"}, "reference_text": "..."}
                            -> audio/wav (48 kHz, 16-bit mono)

The speech-to-text model is not part of this: it stays on audio.cpp (stt on port 8090). Only the voice out changes.
Start it with scripts/start-luxtts-server.ps1 (it reads the paths from voice-city.config.json, "luxtts").

Usage: python -I luxtts-server.py --src <LuxTTS source folder> [--port 8092] [--device cuda] [--default-ref ref.wav]
The source folder is the LuxTTS repository (it holds zipvoice/). Install its requirements in the Python you run this with
(docs/voice.md, "LuxTTS"). The model weights come from Hugging Face on first start (YatharthS/LuxTTS).
"""
import argparse
import base64
import hashlib
import io
import json
import os
import sys
import tempfile
import threading
import time
import wave
from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer

ENCODED_CACHE_SIZE = 64   # reference recordings kept encoded (a game voice is ~0.3 s to encode the first time)
MAX_BODY = 32 * 1024 * 1024


def parse_args():
    ap = argparse.ArgumentParser(description='LuxTTS speech server for Voice City')
    ap.add_argument('--src', required=True, help='LuxTTS source folder (contains zipvoice/)')
    ap.add_argument('--host', default='127.0.0.1', help='address to listen on (default: this PC only)')
    ap.add_argument('--port', type=int, default=8092)
    ap.add_argument('--device', default='cuda', help='cuda, cpu or mps')
    ap.add_argument('--steps', type=int, default=4, help='sampling steps (LuxTTS recommends 3 or 4)')
    ap.add_argument('--threads', type=int, default=8, help='processor threads (--device cpu only)')
    ap.add_argument('--default-ref', default='', help='reference wav for requests that send none (the mod\'s warm-up)')
    return ap.parse_args()


def cpu_speed(prompt_tokens, text_tokens):
    """LuxTTS's processor (ONNX) path divides the whole length by its speed, the reference's part too, where the graphics
    card path divides only the new words': short lines came out cut or failed. This is the speed to pass to it so that
    both make the same length. (LuxTTS multiplies what it is passed by 1.3.)"""
    return (prompt_tokens + text_tokens) / (prompt_tokens + text_tokens / 1.3) / 1.3


def load_lux(device, threads):
    import zipvoice.modeling_utils as loading
    from zipvoice.luxvoice import LuxTTS
    if device == 'cpu':  # the reference is transcribed by the model the graphics card path uses, not a smaller second one
        pipeline = loading.pipeline
        loading.pipeline = lambda *a, **k: pipeline(*a, **dict(k, model='openai/whisper-base'))
    return LuxTTS('YatharthS/LuxTTS', device=device, threads=threads)


class Engine:
    """One LuxTTS model, one request at a time (the card runs one generation at a time anyway)."""

    def __init__(self, src, device, steps, default_ref, threads):
        sys.path.insert(0, src)
        self.lux = load_lux(device, threads)  # imports late: the path is only known now
        self.device = device
        self.steps = steps
        self.default_ref = default_ref
        self.lock = threading.Lock()
        self.encoded = {}   # sha256 of the reference bytes -> encoded prompt
        self.order = []

    def encode(self, ref_bytes):
        key = hashlib.sha256(ref_bytes).hexdigest()
        if key in self.encoded:
            return self.encoded[key]
        fd, path = tempfile.mkstemp(suffix='.wav')
        try:
            with os.fdopen(fd, 'wb') as f:
                f.write(ref_bytes)
            enc = self.lux.encode_prompt(path, duration=5, rms=0.01)
        finally:
            os.remove(path)
        self.encoded[key] = enc
        self.order.append(key)
        while len(self.order) > ENCODED_CACHE_SIZE:
            self.encoded.pop(self.order.pop(0), None)
        return enc

    def speak(self, text, ref_bytes):
        """Returns the wav file bytes for text in the voice of ref_bytes."""
        with self.lock:
            enc = self.encode(ref_bytes)
            speed = 1.0
            if self.device == 'cpu':
                speed = cpu_speed(len(enc['prompt_tokens'][0]), len(self.lux.tokenizer.texts_to_token_ids([text])[0]))
            wav = self.lux.generate_speech(text, enc, num_steps=self.steps, t_shift=0.9, speed=speed, return_smooth=False)
        samples = wav.detach().cpu().numpy().reshape(-1)
        pcm = (samples.clip(-1.0, 1.0) * 32767).astype('<i2').tobytes()
        buf = io.BytesIO()
        with wave.open(buf, 'wb') as w:
            w.setnchannels(1)
            w.setsampwidth(2)
            w.setframerate(48000)
            w.writeframes(pcm)
        return buf.getvalue()


def make_handler(engine):
    class Handler(BaseHTTPRequestHandler):
        server_version = 'VoiceCityLuxTTS/1'

        def log_message(self, fmt, *args):  # one line per request, no request bodies (the text is the player's game)
            sys.stdout.write('%s %s\n' % (self.command, self.path.split('?')[0]))
            sys.stdout.flush()

        def send_json(self, code, obj):
            body = json.dumps(obj).encode('utf-8')
            self.send_response(code)
            self.send_header('Content-Type', 'application/json')
            self.send_header('Content-Length', str(len(body)))
            self.end_headers()
            self.wfile.write(body)

        def send_error_json(self, code, message):
            self.send_json(code, {'error': {'message': message}})

        def do_GET(self):
            if self.path == '/health':
                self.send_json(200, {'ok': True, 'engine': 'luxtts', 'device': engine.device})
            elif self.path == '/v1/audio/voices':
                self.send_json(200, {'voices': []})
            else:
                self.send_error_json(404, 'no such route')

        def do_POST(self):
            if self.path != '/v1/audio/speech':
                return self.send_error_json(404, 'no such route')
            try:
                length = int(self.headers.get('Content-Length', '0'))
            except ValueError:
                return self.send_error_json(400, 'bad Content-Length')
            if length <= 0 or length > MAX_BODY:
                return self.send_error_json(400, 'body missing or too large')
            try:
                req = json.loads(self.rfile.read(length).decode('utf-8'))
            except (ValueError, UnicodeDecodeError):
                return self.send_error_json(400, 'body is not JSON')
            text = req.get('input') if isinstance(req, dict) else None
            if not isinstance(text, str) or not text.strip():
                return self.send_error_json(400, 'input (the words to say) is missing')
            ref = req.get('voice_ref') if isinstance(req.get('voice_ref'), dict) else {}
            ref_bytes = None
            if ref.get('data'):
                try:
                    ref_bytes = base64.b64decode(ref['data'])
                except (ValueError, TypeError):
                    return self.send_error_json(400, 'voice_ref.data is not base64')
            elif engine.default_ref:
                with open(engine.default_ref, 'rb') as f:
                    ref_bytes = f.read()
            if not ref_bytes:
                return self.send_error_json(400, 'no voice: send voice_ref (a reference recording) with the request')
            t0 = time.time()
            try:
                wav = engine.speak(text.strip(), ref_bytes)
            except Exception as e:  # report it to the mod instead of dropping the connection
                sys.stdout.write('speech failed: %s\n' % type(e).__name__)
                sys.stdout.flush()
                return self.send_error_json(500, 'the model failed: %s' % type(e).__name__)
            sys.stdout.write('speech: %.2f s of audio in %.2f s\n' % (len(wav) / 96000.0, time.time() - t0))
            sys.stdout.flush()
            self.send_response(200)
            self.send_header('Content-Type', 'audio/wav')
            self.send_header('Content-Length', str(len(wav)))
            self.end_headers()
            self.wfile.write(wav)

    return Handler


def main():
    args = parse_args()
    if args.host not in ('127.0.0.1', 'localhost', '::1'):
        print('WARNING: listening on %s, not only on this PC. Nothing here checks a key.' % args.host, flush=True)
    if args.default_ref and not os.path.isfile(args.default_ref):
        print('no default reference at %s' % args.default_ref, flush=True)
        return 1
    print('loading LuxTTS on %s ...' % args.device, flush=True)
    engine = Engine(args.src, args.device, args.steps, args.default_ref, args.threads)
    httpd = ThreadingHTTPServer((args.host, args.port), make_handler(engine))
    print('luxtts server ready: http://%s:%d' % (args.host, args.port), flush=True)
    try:
        httpd.serve_forever()
    except KeyboardInterrupt:
        pass
    return 0


if __name__ == '__main__':
    sys.exit(main())

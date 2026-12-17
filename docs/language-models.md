# Language models

The language model decides what the NPC says, how it feels, what it does, and which two replies you are offered next. The
plugin talks to it over HTTP, so any server that speaks one of two wire formats works: **OpenAI's `/chat/completions`** or
**Anthropic's `/messages`**. HTTPS is supported (WinHTTP).

## Choosing a provider

Set `provider=` in `ViceVersa.llm.ini` (the launcher's Play tab and `scripts\vice-versa.ps1` write it for you):

| `provider=` | Default address | Model | Key | Notes |
|---|---|---|---|---|
| `llama` (default; `local` is an alias) | `http://127.0.0.1:8089/v1` | ignored by the server | the key `start-llm-server.ps1` made | the only provider that gets a **grammar** (see below), prompt read-ahead and cache reuse |
| `ollama` | `http://127.0.0.1:11434/v1` | **required** (`model=llama3.1:8b`...) | none | |
| `lmstudio` | `http://127.0.0.1:1234/v1` | **required** | none | start LM Studio's local server |
| `openai` | `https://api.openai.com/v1` | `gpt-4o-mini` | `api_key=` | |
| `deepseek` | `https://api.deepseek.com/v1` | `deepseek-chat` | `api_key=` | cheap and quick |
| `openrouter` | `https://openrouter.ai/api/v1` | **required** | `api_key=` | one key, many models |
| `claude` (`anthropic`) | `https://api.anthropic.com/v1` | `claude-haiku-4-5` | `api_key=` | the `/messages` dialect |
| `groq` | `https://api.groq.com/openai/v1` | `llama-3.3-70b-versatile` | `api_key=` | very low latency |
| `mistral` | `https://api.mistral.ai/v1` | `mistral-small-latest` | `api_key=` | |
| `custom` | **`base_url=` required** | **required** | `api_key=` if the server wants one | any OpenAI-compatible server: vLLM, text-generation-webui, LiteLLM, a company gateway... |

`model=` and `base_url=` in the ini override any preset. The ini key reference is in [settings.md](settings.md).

A hosted provider is a one-liner:

```powershell
# put DEEPSEEK_API_KEY=... in .env, then
powershell -ExecutionPolicy Bypass -File scripts\vice-versa.ps1 -Provider deepseek -NoLaunch
```

`scripts\vice-versa.ps1` knows `local`, `remote`, `deepseek`, `openai`, `openrouter`, `claude`, `groq`, `mistral`, `custom`; it
writes only the keys it owns (`provider`, `model`, `base_url`, `api_key`, timeouts, sampling) and **keeps every other key** of
your ini. The previous file is saved as `ViceVersa.llm.ini.bak`.

## Which models have been tried

Be careful what you read into the presets above: a preset only means the mod knows the address and the wire format, and a
unit test builds a request and reads a canned reply. It does not mean a model was run.

| Model | How far it was tried |
|---|---|
| DeepSeek `deepseek-chat` (`provider=deepseek`) | **played** (dozens of turns in the game) and run through [`llmtest try-model`](#try-a-model-before-you-play-it): 7 of 7 answers read, 0.6-1.2 s each. In a longer game session roughly one answer in ten came back in a shape the mod had to repair or could not read (see below). |
| A local `llama-server` with a grammar (`provider=llama`) | **played** during development; the grammar makes every answer readable. |
| Claude, OpenAI, Groq, Mistral, OpenRouter, Ollama, LM Studio | the request and the reply are **unit-tested against a mock** server in each dialect; no real model was called, so *you* may find a quirk. Please report it. |
| `provider=custom` | any server that speaks `/chat/completions`: untested by definition, hence the next section. |

What went wrong with a real model, and what the mod does about it: the answer has to be one line of seven `|`-separated
fields, and a model sometimes breaks that. The mod repairs the common slips: a line break instead of the bar after the words
(`say:Words.` newline `amused|stay|...`), an extra `|` inside the words, an answer broken over several lines, a mood or act
that is not on the list (`mollified` becomes the nearest mood), code fences. Two shapes are still unreadable, the two reply
labels swapped with their lines, and a missing field. Then the NPC answers with a recorded line from the game (or a fallback
line, if on), so the street never goes silent. `ViceVersa.log` says which turn fell back and why.

## What the model has to do

Every turn the model gets a system prompt, a scene description, and what was said, and must answer **one line of seven
fields** separated by `|`:

```
line | mood | act | a_label | a_line | x_label | x_line
say:Sorry, I don't have any change on me.|neutral|stay|<label>|<your line>|<label>|<your line>
```

- `line`: the NPC's answer (`say:` plus free words when the voice server can speak them, otherwise one of its recorded lines).
- `mood`, `act`: from fixed lists (stay, walk_away, flee, fight, follow, stop_following, hands_up, smoke, drink, dance,
  phone, cheer, stretch).
- the last four: the two replies you are offered next (the friendlier `a`, the bolder `x`): a button label and a recorded
  line of your character, both from lists in the prompt.

A model that is good at following a format, answering in English in character, in under ~200 tokens, works. Practical advice:

- **Turn reasoning off.** A "thinking" model spends its token budget thinking and returns an empty answer, and the turn falls
  back to the script. `start-llm-server.ps1` starts llama-server with `--reasoning off`. For a server you start yourself, set
  `reasoning=off` in the ini (the request then asks the chat template not to think), or disable thinking in the server.
- **Latency matters more than size.** An NPC waits `wait_ms` (2.5 s) for the model after a menu choice and `wait_spoken_ms`
  (9 s) after you spoke. Past that it falls back to a recorded line. A 7-14B model on a GPU, or a fast hosted one, feels right.
- **Streaming**: with `stream_say=1` (default) the mod reads the answer as it is written and starts speaking the first
  clause while the rest is still coming.
- **llama-server's grammar.** With `provider=llama` the answer is *held* to the lists of valid names (GBNF grammar), so even a
  small model cannot invent a label. Other providers get no grammar; the mod repairs near misses (`Neutral` for `neutral`,
  a truncated name) and strips code fences, and a turn that cannot be read falls back to the script.

## Try a model before you play it

`llmtest.exe` (built with the plugin, [building.md](building.md); it needs neither the game nor ViceHook) can ask the model your
`ViceVersa.llm.ini` names the way the mod does: the mod's own system prompt, a scene, and six things a player might say, plus one
menu choice. It reads each answer with the mod's own reader and says how many were readable and how long they took:

```powershell
plugin\build\Release\llmtest.exe try-model                       # finds ViceVersa.llm.ini in your mods folder
plugin\build\Release\llmtest.exe try-model C:\path\to\ViceVersa.llm.ini
```

```
[3] Give me your wallet.
    ok in 838 ms: say:Whoa, okay, I don't have much on me, just tips from my shift. | scared | hands_up
...
== 7 of 7 answers read, 7 in free words; median 838 ms (slowest 1243 ms)
   Good: this model follows the format.
```

It sends seven small requests to whatever server the ini names (a hosted one is billed as usual: a few cents at most) and
prints nothing of your key. `VICEVERSA_TRY_KEY` in the environment overrides `api_key=`, if you keep the key out of the ini.
A model that reads **9 of 10 or better** is good; **7 of 10** is usable (the odd turn falls back to a recorded line); below that,
read the line it printed under `the model wrote:`, then try the points in *What the model has to do* (reasoning off, a bigger or
better instruction-following model) or another model. It also warns when the median latency is over `wait_ms`.

## Running a model locally

### llama.cpp (recommended)

1. Download a [llama.cpp release](https://github.com/ggml-org/llama.cpp/releases) for your GPU (CUDA, Vulkan, HIP) and unpack
   it, or build it. You need `llama-server.exe`.
2. Download an instruction-tuned **GGUF** model (e.g. from Hugging Face). A Qwen- or Llama-family instruct model of 7-35B is
   a good start; a mixture-of-experts model is fast for its size.
3. Tell the scripts where they are, in `vice-versa.config.json`:

   ```json
   "llm": {
     "exe":   "C:\\llm\\llama-server.exe",
     "model": "C:\\llm\\models\\your-model.gguf",
     "port":  8089,
     "args":  ["-ngl", "99", "-fa", "on", "-c", "8192", "-np", "1", "--reasoning", "off", "--no-webui", "--cors-origins", "localhost"]
   }
   ```

   `args` replaces the defaults shown (all of which suit the mod; add `-t <threads>`, `-ncmoe <n>` to keep MoE experts in RAM
   and save VRAM, or `-ot ...`). `--reasoning off` needs a recent llama.cpp; with an older one drop it and set `reasoning=off` in
   the ini.
4. `powershell -File scripts\start-llm-server.ps1` starts it. It binds `127.0.0.1` only, with no web UI, at below-normal
   priority so the game keeps the CPU, and takes requests only with an **API key**: the first run writes a random one as
   `api_key=` in `ViceVersa.llm.ini` (the mod reads it from there) and passes it to the server through the environment
   (`LLAMA_API_KEY`), never on the command line. The launcher's **Play** button does the same and waits for the port.

Memory: leave room for the game. Keep a model's weights partly in RAM (`-ncmoe`, fewer `-ngl` layers) if VRAM is tight.

### Ollama, LM Studio, vLLM and others

Start the server as usual and point the mod at it:

```ini
provider=ollama
model=llama3.1:8b
reasoning=off
```

or, for anything OpenAI-compatible:

```ini
provider=custom
base_url=http://127.0.0.1:8000/v1
model=my-model
api_key=
```

### A model on another machine

Add a `remote` section to `vice-versa.config.json` and the launcher grows a card for it; `-Provider remote` selects it in the script:

```json
"remote": { "label": "Server in the other room", "baseUrl": "http://192.168.1.20:8080/v1", "model": "", "reasoning": "on" }
```

Use `reasoning: "off"` when that server was started with reasoning enabled. Put a key in `.env` as
`VICEVERSA_REMOTE_API_KEY` if it wants one. Do not expose an unauthenticated model server to the internet; a VPN
(Tailscale, WireGuard) or an authenticating reverse proxy is the usual answer.

## Other models and APIs, the short version

| What you have | What to do |
|---|---|
| A local server (Ollama, LM Studio, vLLM, text-generation-webui, KoboldCpp, LocalAI...) | `provider=custom`, `base_url=http://127.0.0.1:<port>/v1`, `model=<its model name>`. Turn thinking off (`reasoning=off`). |
| A hosted API that offers an **OpenAI-compatible** endpoint (Together, Fireworks, xAI, Google's Gemini compatibility endpoint, Cerebras, Perplexity, a company gateway...) | `provider=custom`, its `base_url` (the part before `/chat/completions`, as its documentation gives it), `model=`, `api_key=`. The addresses are in each provider's docs; none of these was run. |
| An API with **its own format** (Azure OpenAI's deployment URLs and `api-key` header, Bedrock, Vertex, Cohere's own API...) | Put a translator in front: [LiteLLM](https://github.com/BerriAI/litellm) or any OpenAI-compatible gateway turns almost every provider into `/chat/completions`; then it is the row above. Or add a dialect to the plugin (below). |
| A server that needs an **extra header** or a different path | `base_url=` takes a path, so a path difference is covered (`base_url=https://host/api/openai/v1`). A fixed extra header is not supported today: use a gateway that adds it. |
| A model that answers badly | `llmtest try-model` (above) shows how. Lower `temperature`, raise `max_tokens` if answers are cut off, turn reasoning off, or choose a stronger instruction-following model. |

For a model to work it has to follow a format, answer in under ~200 tokens, and not think out loud; size matters less than
that, and latency matters more than size.

A one-line `ViceVersa.llm.ini` for any OpenAI-compatible server:

```ini
provider=custom
base_url=https://api.example.com/v1
model=the-model-name
api_key=sk-...
reasoning=off
```

Then `llmtest try-model`, then play. If it works well, a preset makes the next person's life easier: see the next section.

## Adding a provider

- **An OpenAI-compatible API** needs no code: use `provider=custom` with `base_url=` and `model=` and `api_key=`.
  To make it a named preset, add one row to `kPresets` in [`plugin/provider.cpp`](../plugin/provider.cpp):

  ```cpp
  {"together", "https://api.together.xyz/v1", "meta-llama/Llama-3.3-70B-Instruct-Turbo", "/chat/completions",
   Dialect::OpenAi, /*grammar*/ false, /*keyRequired*/ true, /*modelRequired*/ true},
  ```

  plus the same name in [`scripts/vice-versa.ps1`](../scripts/vice-versa.ps1) (`$Presets`, the `ValidateSet`) and, for a card,
  in `launcher/config.js` (`CARD_TEXT`).
- **A different wire format** is a new `Dialect` value and one branch each in `requestBody`, `readReply`, `streamedText` and
  `headers` of `provider.cpp` (the Anthropic branch is the example to copy). Add a case to `llmtest.cpp` that builds a request
  and reads a canned reply.
- Run `llmtest.exe`: the provider tests check every preset resolves, requests are valid JSON and replies parse.

See [extending.md](extending.md) for the checklist.

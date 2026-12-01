# Chapter 9: Audio

The Audio API provides speech synthesis (text-to-speech), transcription
(speech-to-text), and translation capabilities.

## Speech (Text-to-Speech)

The speech endpoint generates audio from text:

```cpp
namespace low = openapipp::low;

low::HttpClient http(low::from_env());

// Returns audio bytes, not JSON.
std::string bytes = low::audio_speech_create(http, R"({
  "model": "tts-1", "voice": "alloy", "input": "Hello."
})");
```

Available voices include `"alloy"`, `"echo"`, `"fable"`, `"onyx"`, `"nova"`,
and `"shimmer"`. Supported formats are `mp3`, `opus`, `aac`, `flac`, `wav`,
and `pcm`.

## Transcriptions

The transcriptions endpoint converts audio to text:

```cpp
// form is an openapipp::http::MultipartForm with model and file parts.
auto transcript = low::audio_transcription_create(http, std::move(form));
```

The `model` parameter accepts `whisper-1`. Supported input formats include
`mp3`, `mp4`, `mpeg`, `mpga`, `m4a`, `wav`, and `webm`.

## Translations

The translations endpoint translates audio to English text:

```cpp
// form contains the translation model and audio file.
auto translation = low::audio_translation_create(http, std::move(form));
```

## Voices

The voices API lists available text-to-speech voices:

```cpp
// List available voices
// GET /audio/voices
```

## Next Steps

The next chapter covers the Images API for generating, editing, and
creating variations of images.

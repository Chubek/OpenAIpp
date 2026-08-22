
#pragma once

#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <initializer_list>
#include <limits>
#include <optional>
#include <sstream>
#include <stdexcept>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include <httplib.h>

static_assert (__cplusplus >= 202002L, "openaipp requires C++20");

// Optional high-level DSL layer (header-only dependency)
#include <MetaTk/DSLtk/DSLtk.hpp>

namespace openaipp_low
{

struct HttpError final : std::runtime_error
{
  int http_status = 0;
  httplib::Error transport_error = httplib::Error::Unknown;
  std::string response_body;

  explicit HttpError (std::string message)
      : std::runtime_error (std::move (message))
  {
  }
};

struct ClientConfig
{
  std::string base_url
      = std::getenv ("OPENAI_BASE") || "https://api.openai.com/v1";
  std::string api_key;
  std::string organization;
  std::string project;
  std::string user_agent = std::getenv ("OPENAI_USER_AGENT") || "openaipp";
  int timeout_seconds = 60;
};

inline void
require_nonempty (std::string_view value, std::string_view name)
{
  if (value.empty ())
    throw std::invalid_argument (std::string (name) + " must not be empty");
}

inline std::string
url_encode_path_segment (std::string_view value)
{
  static constexpr char hex[] = "0123456789ABCDEF";
  std::string out;
  out.reserve (value.size ());

  for (unsigned char c : value)
    {
      const bool unreserved = (c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z')
                              || (c >= '0' && c <= '9') || c == '-' || c == '_'
                              || c == '.' || c == '~';
      if (unreserved)
        out.push_back (static_cast<char> (c));
      else
        {
          out.push_back ('%');
          out.push_back (hex[c >> 4]);
          out.push_back (hex[c & 0x0f]);
        }
    }

  return out;
}

inline std::string
json_escape (std::string_view value)
{
  std::string out;
  out.reserve (value.size () + 2);

  for (unsigned char c : value)
    {
      switch (c)
        {
        case '"':
          out += "\\\"";
          break;
        case '\\':
          out += "\\\\";
          break;
        case '\b':
          out += "\\b";
          break;
        case '\f':
          out += "\\f";
          break;
        case '\n':
          out += "\\n";
          break;
        case '\r':
          out += "\\r";
          break;
        case '\t':
          out += "\\t";
          break;
        default:
          if (c < 0x20)
            {
              out += "\\u00";
              static constexpr char hex[] = "0123456789abcdef";
              out.push_back (hex[c >> 4]);
              out.push_back (hex[c & 0x0f]);
            }
          else
            out.push_back (static_cast<char> (c));
        }
    }

  return out;
}

inline std::string
json_string (std::string_view value)
{
  return '"' + json_escape (value) + '"';
}

inline std::string
json_array (const std::vector<std::string> &values)
{
  std::string out = "[";
  bool first = true;
  for (const auto &value : values)
    {
      if (!first)
        out += ',';
      first = false;
      out += json_string (value);
    }
  out += ']';
  return out;
}

struct JsonField
{
  std::string name;
  std::string value_json;
};

inline std::string
json_object (std::initializer_list<JsonField> fields)
{
  std::string out = "{";
  bool first = true;
  for (const auto &field : fields)
    {
      if (field.name.empty () || field.value_json.empty ())
        continue;
      if (!first)
        out += ',';
      first = false;
      out += json_string (field.name);
      out += ':';
      out += field.value_json;
    }
  out += '}';
  return out;
}

inline std::string
json_number (double value)
{
  if (!std::isfinite (value))
    throw std::invalid_argument ("JSON number must be finite");

  std::ostringstream oss;
  oss.precision (std::numeric_limits<double>::max_digits10);
  oss << value;
  return oss.str ();
}

inline std::string
getenv_string (const char *name)
{
  if (name == nullptr)
    return {};
  if (const char *v = std::getenv (name))
    return std::string (v);
  return {};
}

inline ClientConfig
from_env ()
{
  ClientConfig cfg;
  cfg.api_key = getenv_string ("OPENAI_API_KEY");
  cfg.organization = getenv_string ("OPENAI_ORG_ID");
  cfg.project = getenv_string ("OPENAI_PROJECT_ID");
  return cfg;
}

struct ParsedUrl
{
  std::string scheme;
  std::string host;
  int port = 0;
  std::string base_path;
};

inline ParsedUrl
parse_base_url (std::string_view base_url)
{
  // Very small URL parser: scheme://host[:port][/path]
  auto scheme_pos = base_url.find ("://");
  if (scheme_pos == std::string_view::npos)
    throw std::invalid_argument (
        "base_url must contain scheme (e.g. https://)");

  ParsedUrl out;
  out.scheme = std::string (base_url.substr (0, scheme_pos));
  if (out.scheme != "http" && out.scheme != "https")
    throw std::invalid_argument ("unsupported URL scheme: " + out.scheme);

#if !defined(CPPHTTPLIB_OPENSSL_SUPPORT)
  if (out.scheme == "https")
    throw std::invalid_argument (
        "https base_url requires CPPHTTPLIB_OPENSSL_SUPPORT; enable "
        "OPENAIPP_ENABLE_OPENSSL or use http");
#endif

  auto rest = base_url.substr (scheme_pos + 3);
  auto slash = rest.find ('/');
  auto hostport
      = (slash == std::string_view::npos) ? rest : rest.substr (0, slash);
  out.base_path = (slash == std::string_view::npos)
                      ? std::string{}
                      : std::string (rest.substr (slash));
  if (!out.base_path.empty () && out.base_path.back () == '/')
    out.base_path.pop_back ();

  auto colon = hostport.rfind (':');
  if (colon != std::string_view::npos)
    {
      out.host = std::string (hostport.substr (0, colon));
      auto port_sv = hostport.substr (colon + 1);
      if (port_sv.empty ())
        throw std::invalid_argument ("base_url has empty port");
      try
        {
          out.port = std::stoi (std::string (port_sv));
        }
      catch (...)
        {
          throw std::invalid_argument ("base_url port must be an integer");
        }
      if (out.port <= 0 || out.port > 65535)
        throw std::invalid_argument ("base_url port must be in 1..65535");
    }
  else
    {
      out.host = std::string (hostport);
      if (out.scheme == "https")
        out.port = 443;
      else if (out.scheme == "http")
        out.port = 80;
    }

  if (out.host.empty ())
    throw std::invalid_argument ("base_url host is empty");

  return out;
}

inline std::string
append_query (std::string path, std::initializer_list<JsonField> params)
{
  bool first = true;
  for (const auto &param : params)
    {
      if (param.name.empty () || param.value_json.empty ())
        continue;
      path += first ? '?' : '&';
      first = false;
      path += url_encode_path_segment (param.name);
      path += '=';
      path += url_encode_path_segment (param.value_json);
    }
  return path;
}

inline httplib::Headers
default_headers (const ClientConfig &cfg)
{
  httplib::Headers headers;
  if (!cfg.user_agent.empty ())
    headers.emplace ("User-Agent", cfg.user_agent);
  headers.emplace ("Accept", "application/json");
  headers.emplace ("Content-Type", "application/json");
  if (!cfg.api_key.empty ())
    headers.emplace ("Authorization", "Bearer " + cfg.api_key);
  if (!cfg.organization.empty ())
    headers.emplace ("OpenAI-Organization", cfg.organization);
  if (!cfg.project.empty ())
    headers.emplace ("OpenAI-Project", cfg.project);
  return headers;
}

class HttpClient
{
public:
  explicit HttpClient (ClientConfig cfg)
      : cfg_ (std::move (cfg)), parsed_ (parse_base_url (cfg_.base_url)),
        cli_ (parsed_.scheme + "://" + parsed_.host + ":"
              + std::to_string (parsed_.port))
  {
    cli_.set_read_timeout (cfg_.timeout_seconds, 0);
    cli_.set_write_timeout (cfg_.timeout_seconds, 0);
    cli_.set_connection_timeout (cfg_.timeout_seconds, 0);
  }

  const ClientConfig &
  config () const
  {
    return cfg_;
  }

  std::string
  get (std::string_view path)
  {
    return request_json ("GET", path, std::nullopt);
  }

  std::string
  del (std::string_view path)
  {
    return request_json ("DELETE", path, std::nullopt);
  }

  std::string
  post (std::string_view path, std::string body)
  {
    return request_json ("POST", path, std::move (body));
  }

  std::string
  patch (std::string_view path, std::string body)
  {
    return request_json ("PATCH", path, std::move (body));
  }

private:
  std::string
  request_json (std::string_view method, std::string_view path,
                std::optional<std::string> body)
  {
    auto headers = default_headers (cfg_);
    const std::string full_path = parsed_.base_path + std::string (path);

    httplib::Result res;
    if (method == "GET")
      res = cli_.Get (full_path, headers);
    else if (method == "DELETE")
      res = cli_.Delete (full_path, headers);
    else if (method == "POST")
      res = cli_.Post (full_path, headers, body.value_or (""),
                       "application/json");
    else if (method == "PATCH")
      res = cli_.Patch (full_path, headers, body.value_or (""),
                        "application/json");
    else
      throw std::invalid_argument ("unsupported HTTP method");

    if (!res)
      {
        HttpError err ("transport error: "
                       + httplib::to_string (res.error ()));
        err.transport_error = res.error ();
        throw err;
      }

    if (res->status < 200 || res->status >= 300)
      {
        HttpError err ("http error: status=" + std::to_string (res->status));
        err.http_status = res->status;
        err.response_body = res->body;
        throw err;
      }

    return res->body;
  }

private:
  ClientConfig cfg_;
  ParsedUrl parsed_;
  httplib::Client cli_;
};

// ------------------------------------------------------------
// Low-level endpoints (naive, string-in/string-out)
// ------------------------------------------------------------

inline std::string
models_list (HttpClient &http)
{
  return http.get ("/models");
}

inline std::string
models_retrieve (HttpClient &http, std::string_view model)
{
  require_nonempty (model, "model");
  return http.get ("/models/" + url_encode_path_segment (model));
}

inline std::string
models_delete (HttpClient &http, std::string_view model)
{
  require_nonempty (model, "model");
  return http.del ("/models/" + url_encode_path_segment (model));
}

inline std::string
responses_create (HttpClient &http, std::string body_json)
{
  return http.post ("/responses", std::move (body_json));
}

inline std::string
responses_retrieve (HttpClient &http, std::string_view response_id)
{
  require_nonempty (response_id, "response_id");
  return http.get ("/responses/" + url_encode_path_segment (response_id));
}

inline std::string
responses_delete (HttpClient &http, std::string_view response_id)
{
  require_nonempty (response_id, "response_id");
  return http.del ("/responses/" + url_encode_path_segment (response_id));
}

inline std::string
responses_cancel (HttpClient &http, std::string_view response_id)
{
  require_nonempty (response_id, "response_id");
  return http.post (
      "/responses/" + url_encode_path_segment (response_id) + "/cancel", "{}");
}

inline std::string
chat_completions_create (HttpClient &http, std::string body_json)
{
  return http.post ("/chat/completions", std::move (body_json));
}

inline std::string
embeddings_create (HttpClient &http, std::string body_json)
{
  return http.post ("/embeddings", std::move (body_json));
}

inline std::string
moderations_create (HttpClient &http, std::string body_json)
{
  return http.post ("/moderations", std::move (body_json));
}

inline std::string
images_generate (HttpClient &http, std::string body_json)
{
  return http.post ("/images/generations", std::move (body_json));
}

inline std::string
images_edit (HttpClient &http, std::string body_json)
{
  return http.post ("/images/edits", std::move (body_json));
}

inline std::string
images_variation (HttpClient &http, std::string body_json)
{
  return http.post ("/images/variations", std::move (body_json));
}

inline std::string
audio_speech_create (HttpClient &http, std::string body_json)
{
  return http.post ("/audio/speech", std::move (body_json));
}

inline std::string
audio_transcription_create (HttpClient &http, std::string body_json)
{
  return http.post ("/audio/transcriptions", std::move (body_json));
}

inline std::string
audio_translation_create (HttpClient &http, std::string body_json)
{
  return http.post ("/audio/translations", std::move (body_json));
}

inline std::string
files_list (HttpClient &http)
{
  return http.get ("/files");
}

inline std::string
files_retrieve (HttpClient &http, std::string_view file_id)
{
  require_nonempty (file_id, "file_id");
  return http.get ("/files/" + url_encode_path_segment (file_id));
}

inline std::string
files_content (HttpClient &http, std::string_view file_id)
{
  require_nonempty (file_id, "file_id");
  return http.get ("/files/" + url_encode_path_segment (file_id) + "/content");
}

inline std::string
files_delete (HttpClient &http, std::string_view file_id)
{
  require_nonempty (file_id, "file_id");
  return http.del ("/files/" + url_encode_path_segment (file_id));
}

inline std::string
uploads_create (HttpClient &http, std::string body_json)
{
  return http.post ("/uploads", std::move (body_json));
}

inline std::string
uploads_cancel (HttpClient &http, std::string_view upload_id)
{
  require_nonempty (upload_id, "upload_id");
  return http.post (
      "/uploads/" + url_encode_path_segment (upload_id) + "/cancel", "{}");
}

inline std::string
uploads_complete (HttpClient &http, std::string_view upload_id,
                  std::string body_json)
{
  require_nonempty (upload_id, "upload_id");
  return http.post ("/uploads/" + url_encode_path_segment (upload_id)
                        + "/complete",
                    std::move (body_json));
}

inline std::string
batches_list (HttpClient &http)
{
  return http.get ("/batches");
}

inline std::string
batches_create (HttpClient &http, std::string body_json)
{
  return http.post ("/batches", std::move (body_json));
}

inline std::string
batches_retrieve (HttpClient &http, std::string_view batch_id)
{
  require_nonempty (batch_id, "batch_id");
  return http.get ("/batches/" + url_encode_path_segment (batch_id));
}

inline std::string
batches_cancel (HttpClient &http, std::string_view batch_id)
{
  require_nonempty (batch_id, "batch_id");
  return http.post (
      "/batches/" + url_encode_path_segment (batch_id) + "/cancel", "{}");
}

inline std::string
fine_tuning_jobs_list (HttpClient &http)
{
  return http.get ("/fine_tuning/jobs");
}

inline std::string
fine_tuning_jobs_create (HttpClient &http, std::string body_json)
{
  return http.post ("/fine_tuning/jobs", std::move (body_json));
}

inline std::string
fine_tuning_jobs_retrieve (HttpClient &http,
                           std::string_view fine_tuning_job_id)
{
  require_nonempty (fine_tuning_job_id, "fine_tuning_job_id");
  return http.get ("/fine_tuning/jobs/"
                   + url_encode_path_segment (fine_tuning_job_id));
}

inline std::string
fine_tuning_jobs_cancel (HttpClient &http, std::string_view fine_tuning_job_id)
{
  require_nonempty (fine_tuning_job_id, "fine_tuning_job_id");
  return http.post ("/fine_tuning/jobs/"
                        + url_encode_path_segment (fine_tuning_job_id)
                        + "/cancel",
                    "{}");
}

inline std::string
vector_stores_list (HttpClient &http)
{
  return http.get ("/vector_stores");
}

inline std::string
vector_stores_create (HttpClient &http, std::string body_json)
{
  return http.post ("/vector_stores", std::move (body_json));
}

inline std::string
vector_stores_retrieve (HttpClient &http, std::string_view vector_store_id)
{
  require_nonempty (vector_store_id, "vector_store_id");
  return http.get ("/vector_stores/"
                   + url_encode_path_segment (vector_store_id));
}

inline std::string
vector_stores_modify (HttpClient &http, std::string_view vector_store_id,
                      std::string body_json)
{
  require_nonempty (vector_store_id, "vector_store_id");
  return http.post ("/vector_stores/"
                        + url_encode_path_segment (vector_store_id),
                    std::move (body_json));
}

inline std::string
vector_stores_delete (HttpClient &http, std::string_view vector_store_id)
{
  require_nonempty (vector_store_id, "vector_store_id");
  return http.del ("/vector_stores/"
                   + url_encode_path_segment (vector_store_id));
}

inline std::string
assistants_list (HttpClient &http)
{
  return http.get ("/assistants");
}

inline std::string
assistants_create (HttpClient &http, std::string body_json)
{
  return http.post ("/assistants", std::move (body_json));
}

inline std::string
assistants_retrieve (HttpClient &http, std::string_view assistant_id)
{
  require_nonempty (assistant_id, "assistant_id");
  return http.get ("/assistants/" + url_encode_path_segment (assistant_id));
}

inline std::string
assistants_modify (HttpClient &http, std::string_view assistant_id,
                   std::string body_json)
{
  require_nonempty (assistant_id, "assistant_id");
  return http.post ("/assistants/" + url_encode_path_segment (assistant_id),
                    std::move (body_json));
}

inline std::string
assistants_delete (HttpClient &http, std::string_view assistant_id)
{
  require_nonempty (assistant_id, "assistant_id");
  return http.del ("/assistants/" + url_encode_path_segment (assistant_id));
}

inline std::string
threads_create (HttpClient &http, std::string body_json = "{}")
{
  return http.post ("/threads", std::move (body_json));
}

inline std::string
threads_retrieve (HttpClient &http, std::string_view thread_id)
{
  require_nonempty (thread_id, "thread_id");
  return http.get ("/threads/" + url_encode_path_segment (thread_id));
}

inline std::string
threads_modify (HttpClient &http, std::string_view thread_id,
                std::string body_json)
{
  require_nonempty (thread_id, "thread_id");
  return http.post ("/threads/" + url_encode_path_segment (thread_id),
                    std::move (body_json));
}

inline std::string
threads_delete (HttpClient &http, std::string_view thread_id)
{
  require_nonempty (thread_id, "thread_id");
  return http.del ("/threads/" + url_encode_path_segment (thread_id));
}

inline std::string
thread_messages_list (HttpClient &http, std::string_view thread_id)
{
  require_nonempty (thread_id, "thread_id");
  return http.get ("/threads/" + url_encode_path_segment (thread_id)
                   + "/messages");
}

inline std::string
thread_messages_create (HttpClient &http, std::string_view thread_id,
                        std::string body_json)
{
  require_nonempty (thread_id, "thread_id");
  return http.post ("/threads/" + url_encode_path_segment (thread_id)
                        + "/messages",
                    std::move (body_json));
}

inline std::string
thread_runs_list (HttpClient &http, std::string_view thread_id)
{
  require_nonempty (thread_id, "thread_id");
  return http.get ("/threads/" + url_encode_path_segment (thread_id)
                   + "/runs");
}

inline std::string
thread_runs_create (HttpClient &http, std::string_view thread_id,
                    std::string body_json)
{
  require_nonempty (thread_id, "thread_id");
  return http.post ("/threads/" + url_encode_path_segment (thread_id)
                        + "/runs",
                    std::move (body_json));
}

inline std::string
thread_runs_retrieve (HttpClient &http, std::string_view thread_id,
                      std::string_view run_id)
{
  require_nonempty (thread_id, "thread_id");
  require_nonempty (run_id, "run_id");
  return http.get ("/threads/" + url_encode_path_segment (thread_id) + "/runs/"
                   + url_encode_path_segment (run_id));
}

inline std::string
thread_runs_cancel (HttpClient &http, std::string_view thread_id,
                    std::string_view run_id)
{
  require_nonempty (thread_id, "thread_id");
  require_nonempty (run_id, "run_id");
  return http.post ("/threads/" + url_encode_path_segment (thread_id)
                        + "/runs/" + url_encode_path_segment (run_id)
                        + "/cancel",
                    "{}");
}

} // namespace openaipp_low

namespace openaipp_high
{

using openaipp_low::ClientConfig;
using openaipp_low::HttpClient;

struct ResponseText
{
  std::string json;
};

class Client
{
public:
  explicit Client (ClientConfig cfg) : http_ (std::move (cfg)) {}

  static Client
  from_env ()
  {
    return Client (openaipp_low::from_env ());
  }

  std::string
  models_list_json ()
  {
    return openaipp_low::models_list (http_);
  }

  ResponseText
  responses_create_json (std::string body_json)
  {
    return { openaipp_low::responses_create (http_, std::move (body_json)) };
  }

  ResponseText
  chat_completions_create_json (std::string body_json)
  {
    return { openaipp_low::chat_completions_create (http_,
                                                    std::move (body_json)) };
  }

  ResponseText
  embeddings_create_json (std::string body_json)
  {
    return { openaipp_low::embeddings_create (http_, std::move (body_json)) };
  }

  std::string
  files_list_json ()
  {
    return openaipp_low::files_list (http_);
  }

  std::string
  files_delete_json (std::string_view file_id)
  {
    return openaipp_low::files_delete (http_, file_id);
  }

  const HttpClient &
  http () const
  {
    return http_;
  }
  HttpClient &
  http ()
  {
    return http_;
  }

private:
  HttpClient http_;
};

} // namespace openaipp_high

namespace openaipp_dsl
{

namespace dsl = ::dsl;

struct OpenAI : dsl::DSL<OpenAI, dsl::Pipeline>
{
};

inline constexpr auto
models_list ()
{
  return dsl::pipe ([] (openaipp_high::Client &c)
                      { return c.models_list_json (); });
}

inline constexpr auto
responses_create (std::string body_json)
{
  return dsl::pipe ([b = std::move (body_json)] (openaipp_high::Client &c)
                      { return c.responses_create_json (b).json; });
}

} // namespace openaipp_dsl

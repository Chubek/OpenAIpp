/// @file OpenAIpp/Low/Responses.hpp
/// @brief Raw Responses API endpoints.
#pragma once

#include <string>
#include <string_view>
#include <stdexcept>

#include <OpenAIpp/Low/Client.hpp>
#include <OpenAIpp/Low/Generated.hpp>

namespace openapipp::low
{
inline std::string
responses_create (HttpClient &http, std::string body_json)
{
  return http.post (generated::create_response_path, std::move (body_json));
}

inline std::string
responses_retrieve (HttpClient &http, std::string_view response_id)
{
  if (response_id.empty ())
    throw std::invalid_argument ("response_id must not be empty");
  return http.get (fill_path (generated::get_response_path,
                              { { "response_id", response_id } }));
}

inline std::string
responses_delete (HttpClient &http, std::string_view response_id)
{
  if (response_id.empty ())
    throw std::invalid_argument ("response_id must not be empty");
  return http.del (fill_path (generated::delete_response_path,
                              { { "response_id", response_id } }));
}

inline std::string
responses_cancel (HttpClient &http, std::string_view response_id)
{
  if (response_id.empty ())
    throw std::invalid_argument ("response_id must not be empty");
  return http.post (fill_path (generated::cancel_response_path,
                               { { "response_id", response_id } }),
                    "{}");
}

inline std::string
responses_input_items_list (HttpClient &http, std::string_view response_id,
                            core::QueryParams query = {})
{
  if (response_id.empty ())
    throw std::invalid_argument ("response_id must not be empty");
  return http.get (fill_path (generated::list_input_items_path,
                              { { "response_id", response_id } }),
                   std::move (query));
}
} // namespace openapipp::low

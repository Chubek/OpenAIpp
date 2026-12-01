#include <OpenAIpp.hpp>

#include <cassert>
#include <chrono>
#include <cstdlib>
#include <memory>
#include <string>
#include <utility>
#include <vector>

namespace
{
using namespace openapipp;
using core::json;

struct Mock : http::Transport
{
  std::vector<http::HttpRequest> requests;
  std::vector<http::HttpResponse> scripted;
  bool fail_next = false;

  http::HttpResponse send (const http::HttpRequest &req,
                           const core::CancellationToken &) override
  {
    requests.push_back (req);
    if (std::exchange (fail_next, false))
      throw core::TransportError ("mock timeout", true);
    return scripted.at (requests.size () - 1);
  }

  void add (int status, std::string body)
  {
    http::HttpResponse response;
    response.status = status;
    response.body = std::move (body);
    scripted.push_back (std::move (response));
  }
};

void core_checks ()
{
  if (std::getenv ("OPENAI_BASE_URL"))
    {
      const auto cfg = core::from_env ();
      assert (cfg.base_url == "http://127.0.0.1:9/v1");
      assert (!cfg.verify_tls && cfg.timeout_seconds == 3 && cfg.retry.max_attempts == 1);
    }
  core::ClientConfig cfg;
  cfg.timeout_seconds = 0;
  try { cfg.validate (); assert (false); }
  catch (const core::ConfigError &) {}
  const auto url = core::parse_base_url ("http://[::1]:8080/v1");
  assert (url.ipv6 && url.port == 8080 && url.base_path == "/v1");
  assert (core::append_query ("/x", {{"a", "x &y"}}) == "/x?a=x%20%26y");
  assert (core::ModelId ("mock").value () == "mock");
  try { (void) core::json_parse ("{"); assert (false); }
  catch (const core::JsonError &) {}
}

void requests_and_retries ()
{
  auto m = std::make_shared<Mock> ();
  m->add (429, "{}");
  m->scripted.back ().headers = {{"Retry-After", "1"}};
  m->add (200, R"({"id":"a/b"})");
  auto cfg = core::ClientConfig{};
  cfg.api_key = "mock-key";
  std::vector<std::chrono::milliseconds> waits;
  auto retry = std::make_shared<http::RetryingTransport> (
      m, cfg.retry, [&] (auto delay) { waits.push_back (delay); }, [] { return 0.5; });
  high::Client client (cfg, retry);
  auto model = client.models ().retrieve ("a/b");
  assert (model.id.value () == "a/b");
  assert (waits.size () == 1 && waits[0] == std::chrono::seconds (1));
  assert (m->requests.back ().path == "/models/a%2Fb");
  assert (http::header_value (m->requests.back ().headers, "Authorization") == "Bearer mock-key");
  m->add (429, "{}");
  high::ResponseRequest req;
  req.model = "mock";
  req.input = std::string ("Test");
  req.store = false;
  req.extra["new_field"] = nullptr;
  const auto serialized = req.to_json ();
  assert (serialized.at ("store") == false && serialized.at ("new_field").is_null ());
  assert (!serialized.contains ("temperature"));
  try { (void) client.responses ().create (req); assert (false); }
  catch (const core::ApiError &error) { assert (error.status () == 429); }
  assert (m->requests.size () == 3);
  m->add (200, R"({"id":"resp","output":[{"type":"future","value":9}]})");
  auto response = client.responses ().create (req);
  assert (std::get<high::UnknownItem> (response.output.at (0)).raw.at ("value") == 9);
  m->fail_next = true;
  try { (void) client.responses ().create (req); assert (false); }
  catch (const low::HttpError &) {}
  assert (m->requests.size () == 5 && waits.size () == 1);
}

void streaming ()
{
  stream::SseParser parser;
  std::vector<stream::SseEvent> events;
  for (const char c : std::string (": ignored\r\nevent: test\r\ndata: one\r\ndata:two\r\nid: 7\r\nretry: 25\r\n\r\ndata: tail"))
    for (auto event : parser.feed (std::string_view (&c, 1)))
      events.push_back (std::move (event));
  assert (events.size () == 1 && events[0].event == "test" && events[0].data == "one\ntwo");
  assert (events[0].id == "7" && events[0].retry == 25);
  assert (parser.finish ()->data == "tail");
  try { stream::SseParser limited ({ 4, 20 }); (void) limited.feed ("data: 1234\n"); assert (false); }
  catch (const core::StreamError &) {}
  auto m = std::make_shared<Mock> ();
  m->add (200, "data: {\"choices\":[{\"delta\":{\"content\":\"hi\"}}]}\n\ndata: [DONE]\n\n");
  m->add (200, "event: broken\ndata: {\n\n");
  high::Client client ({}, m);
  high::ChatCompletionRequest request;
  request.model = "mock";
  request.messages.emplace_back ().content = std::string ("Hi");
  const auto summary = stream::stream_chat (client, request, [] (const auto &event) {
    assert (event.delta == "hi");
  });
  assert (summary.events == 1 && summary.done);
  try { stream::stream_chat (client, request, [] (const auto &) {}); assert (false); }
  catch (const core::StreamError &error) { assert (std::string_view (error.what ()).find ("broken") != std::string_view::npos); }
}

#if OPENAIPP_HAS_DSL
void pipeline ()
{
  namespace flow = openapipp::dsl;
  auto m = std::make_shared<Mock> ();
  m->add (200, R"({"id":"r1","output":[{"type":"function_call","name":"lookup","call_id":"c1"}]})");
  m->add (200, R"({"id":"r2","output":[{"type":"message","content":[{"type":"output_text","text":"done"}]}]})");
  high::Client client ({}, m);
  assert ((flow::request () | flow::validate ()).is_err ());
  auto spec = flow::request () | flow::model ("mock") | flow::input ("Hello");
  auto result = spec | flow::agentic (client, [] (const high::FunctionCall &call) {
    assert (call.name == "lookup");
    return json ("result");
  }) | flow::output_text ();
  assert (result.is_ok () && result.unwrap () == "done");
  assert (m->requests.size () == 2);
  const auto body = core::json_parse (std::get<std::string> (m->requests.back ().body.value));
  assert (body.at ("previous_response_id") == "r1" && body.at ("input").at (0).at ("call_id") == "c1");
}
#endif
} // namespace

int main ()
{
  core_checks ();
  requests_and_retries ();
  streaming ();
#if OPENAIPP_HAS_DSL
  pipeline ();
#endif
}

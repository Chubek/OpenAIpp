# Chapter 12: Advanced Topics

## Batches and conversations

`client.batches().create(request)` submits a `high::BatchCreateRequest` using the ID of an uploaded input file. The returned `high::Batch` describes the job, not its completed output. Retrieve the job by ID to check its status, then use the Files API to download any output file.

`client.conversations().create({})` creates a conversation. Use `items_create` and `items_list` on the same API view to add and read items. The wrapper does not offer a list-all-conversations method.

The [vendored-spec registry](../openapi-revision.md) also lists operations without a dedicated wrapper. For example, `client.get_json(path)` and `client.post_json(path, body)` provide an escape hatch for JSON endpoints. Paths are relative to the configured API base URL.

## Request pipelines

With DSL support enabled, compose request values separately from execution:

```cpp
namespace flow = openapipp::dsl;
auto spec = flow::request()
          | flow::model("gpt-4.1")
          | flow::input("Explain RAII in one sentence.");
auto result = spec | flow::execute(client) | flow::output_text();
if (result.is_ok()) {
  std::cout << result.unwrap() << '\n';
}
```

The request-building stages do not send HTTP requests. `execute` validates the request and runs it against the Responses API. The result carries either a value or a `core::Error`.

## Transport and errors

Inject an `http::Transport` when you need deterministic tests. Keep API keys in the environment or supply them through `core::ClientConfig`; do not commit them. Ordinary requests have a bounded retry policy. POST and PATCH are not retried by default, and streams are not retried once body bytes reach the receiver. A streaming callback may return `false` to stop without treating that stop as a transport failure.

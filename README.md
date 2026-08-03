# Multithreaded HTTP Reverse Proxy

A small C++17 reverse proxy built to demonstrate POSIX sockets, basic HTTP/1.1 parsing, a fixed worker pool, and a thread-safe TTL/LRU cache. It implements one understandable HTTP request per connection rather than trying to reproduce a production proxy such as Nginx.

## Features

- Blocking TCP sockets on Linux or macOS
- Four fixed worker threads
- `GET` and `POST` with `Content-Length`
- One backend at `127.0.0.1:9000`
- Partial send and receive handling
- Thread-safe 100-entry LRU cache with a 30-second TTL
- Cache eligibility and response policy checks
- Request logs and atomic counters

## Build

Requirements are a C++17 compiler, CMake 3.16 or newer, and Python 3 for the example backend. Linux is the primary target; the code also builds on macOS.

```bash
cmake -S . -B build
cmake --build build -j
```

## Run

Start the backend:

```bash
python3 backend/backend.py
```

In another terminal, start the proxy:

```bash
./build/reverse_proxy
```

The proxy listens on `8080` and the backend listens on `9000`.

```bash
curl -v http://127.0.0.1:8080/api/products
curl -v http://127.0.0.1:8080/api/products
curl -v -X POST http://127.0.0.1:8080/echo -d 'hello'
```

The repeated GET logs a cache `MISS` followed by a `HIT`. The backend receives only the first request. Stop the proxy with `Ctrl+C`; accepted tasks are drained and workers are joined.

## Request Flow

```text
client -> accept loop -> task queue -> worker
                                      |-- cache hit -> client
                                      `-- backend -> optional cache -> client
```

The accept loop only accepts and submits sockets. A worker exclusively owns each client connection and performs parsing, cache access, backend communication, and response sending. Network calls never run while the queue or cache mutex is held.

## Fixed Configuration

| Setting | Value |
| --- | ---: |
| Proxy port | `8080` |
| Backend | `127.0.0.1:9000` |
| Workers | `4` |
| Cache capacity | `100` entries |
| Cache TTL | `30` seconds |
| Maximum headers | `16 KiB` |
| Maximum request body | `1 MiB` |
| Maximum cached response | `1 MiB` |

These values live in `ProxyConfig`. They are intentionally not exposed through a configuration framework in this first version.

## Cache Policy

Lookup is allowed only for a `GET` without `Authorization`. The key is `GET|<original Host>|<target including query string>`.

A response is cached only when it answers an eligible GET, has status `200`, has no `Set-Cookie`, has no `Cache-Control: private` or `no-store`, and is no larger than 1 MiB. The cached value is the complete raw HTTP response. Expiration uses a monotonic clock.

## Errors

- Malformed, incomplete, oversized, or unsupported request framing: `400 Bad Request`
- Methods other than GET and POST: `405 Method Not Allowed`
- Backend connection, send, or response failure: `502 Bad Gateway`

Every generated error has an accurate `Content-Length` and `Connection: close`.

## Logs and Metrics

Each request logs timestamp, worker thread ID, method, target, status, cache state, response bytes, and latency. Atomic counters track total requests, cache hits, cache misses, and backend failures. The counters remain in memory; this version does not add an administrative endpoint.

## Limitations

- HTTP only; no TLS, HTTP/2, or WebSockets
- One request per client connection
- No chunked request bodies
- One backend and no load balancing
- Blocking network I/O
- Shutdown drains accepted tasks and can wait for blocked client or backend I/O
- No backend connection pool
- No cache revalidation, `Vary`, or write invalidation
- Simultaneous misses can produce duplicate backend requests
- Responses are buffered in memory before being sent

## Optional Benchmark

Run the backend and proxy before using either command:

```bash
ab -n 1000 -c 20 http://127.0.0.1:8080/api/products
wrk -t4 -c20 -d10s http://127.0.0.1:8080/api/products
```

Record results from your own machine before making performance claims.

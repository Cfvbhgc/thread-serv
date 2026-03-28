# thread-serv

A multithreaded HTTP server written in C++17 using raw POSIX threads and sockets. No frameworks, no boost, no nonsense. Just a server that serves files and handles API routes.

I built this mostly to get more comfortable with low-level socket programming and thread pools. It's not nginx. It's not trying to be.

## What it does

- Serves static files from a directory (with automatic `index.html` resolution)
- Handles GET and POST requests
- Thread pool using `pthread_create` / `pthread_join` (not `std::thread`, because the goal was to work with POSIX directly)
- In-memory LRU cache with configurable max size and TTL
- Logs to both stdout and a log file with timestamps
- Custom route handlers so you can add API endpoints
- Graceful shutdown on SIGINT/SIGTERM
- Basic path traversal protection

## Building

You need a C++17 compiler and POSIX threads. Works on macOS and Linux.

```bash
make
```

That's it. Binary ends up at `./thread-serv`.

For a debug build with symbols and no optimization:

```bash
make debug
```

Clean up:

```bash
make clean
```

## Running

```bash
# defaults: port 8080, 4 threads, serves from ./www
./thread-serv

# customize everything
./thread-serv -p 3000 -t 8 -d /var/www/html -l server.log

# all options
./thread-serv --help
```

Then open `http://localhost:8080` in your browser and you should see the demo page.

## API Endpoints (built-in)

The demo registers a few example routes:

```bash
# health check
curl http://localhost:8080/api/health

# echo back your POST body
curl -X POST -d "hello world" http://localhost:8080/api/echo

# submit endpoint
curl -X POST -d '{"key": "value"}' http://localhost:8080/api/submit
```

## Adding your own routes

In `main.cpp`, it's just:

```cpp
srv.add_route("GET", "/api/whatever", [](const ts::http_request& req) {
    ts::http_response resp;
    resp.status_code = 200;
    resp.status_text = "OK";
    resp.body = "your stuff here";
    resp.set_content_type("text/plain");
    return resp;
});
```

## Project structure

```
thread-serv/
  include/          - header files (declarations only, no logic)
  src/              - implementation files (all the actual code)
    main.cpp        - entry point, arg parsing, route registration
    server.cpp      - accept loop, request routing, socket I/O
    thread_pool.cpp - pthread-based work queue
    http_parser.cpp - request parsing, response serialization
    cache.cpp       - LRU cache with TTL expiration
    file_handler.cpp - static file serving with cache integration
    logger.cpp      - thread-safe file + stdout logging
  www/              - static files served by default
  Makefile
```

## Config options

| Flag | Default | Description |
|------|---------|-------------|
| `-p`, `--port` | 8080 | Port to listen on |
| `-t`, `--threads` | 4 | Worker thread count |
| `-d`, `--dir` | ./www | Static files directory |
| `-l`, `--log` | thread_serv.log | Log file path |
| `--cache-size` | 10 | Max cache size in MB |
| `--cache-ttl` | 300 | Cache entry TTL in seconds |

## Known limitations

Being honest about what this doesn't do:

- **No keep-alive.** Every request opens a new connection. The `Connection: close` header is always set. Adding keep-alive would mean tracking connection state per-thread and it wasn't worth the complexity for this project.
- **No chunked transfer encoding.** The whole response is buffered in memory and sent at once. Don't try to serve a 2GB video file through this.
- **No SSL/TLS.** Plain HTTP only. If you need HTTPS, put it behind a reverse proxy.
- **Request size cap.** Requests larger than ~1MB are silently truncated. The initial recv() does a single 8KB read for headers, then reads more if Content-Length says so, but caps at 1MB total.
- **No HTTP/2.** This is HTTP/1.1 only.
- **The JSON in the echo endpoint is hand-built.** No escaping of special characters in the reflected body. If you POST a string with quotes in it, the JSON will be malformed. I know. I didn't want to add a JSON library for a demo.
- **Path traversal protection is basic.** It checks for `..` in the path string rather than using `realpath()`. This works for obvious attacks but a determined attacker with creative encoding might find edge cases.
- **No config file.** Everything is command-line flags. A YAML or TOML config would be nice but felt like scope creep.
- **Signal handling uses a global pointer.** There's no good way around this with POSIX signals. It works fine for a single-server process.

## License

Do whatever you want with it. It's a learning project.

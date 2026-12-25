# Asynchronous tasks

The public task API schedules callable work and returns a standard
`std::future`. It is suitable for bounded background work such as fan-out
processing, preparation, and asynchronous analysis. It is not a hard real-time
scheduling contract.

## API

| API | Purpose |
| --- | --- |
| `Async(function, args...)` | Schedule work and return a future |
| `Yield()` | Yield the current coroutine or operating-system thread |
| `SleepFor(duration)` | Cooperatively sleep in a coroutine or sleep the current thread |
| `USleep(microseconds)` | Microsecond form of the same cooperative sleep |

Include `cyber/task/task.h`. A Bazel target may depend on the convenience
target `@wheelos_core//cyber:cyber` or the narrow public target
`@wheelos_core//cyber/task`.

## Submit work

Initialize Cyber before submitting work:

```cpp
#include <chrono>

#include "cyber/cyber.h"
#include "cyber/task/task.h"

int main(int argc, char** argv) {
  apollo::cyber::Init(argv[0]);

  auto result = apollo::cyber::Async([] {
    apollo::cyber::SleepFor(std::chrono::milliseconds(10));
    return 42;
  });

  int value = result.get();
  apollo::cyber::Clear();
  return value == 42 ? 0 : 1;
}
```

`std::future::get()` waits for completion and rethrows an exception from the
task. Save futures that carry required results instead of discarding them.

For fan-out work:

```cpp
std::vector<std::future<Result>> tasks;
for (const auto& input : inputs) {
  tasks.push_back(apollo::cyber::Async(Process, input));
}

for (auto& task : tasks) {
  Consume(task.get());
}
```

## Runtime behavior

In normal Cyber reality mode, `Async()` submits through the Cyber task
manager. In simulation mode, the same API uses `std::async`, so task
placement and timing do not describe the Cyber scheduler.

Inside a Cyber coroutine:

- prefer `Yield()`, `SleepFor()`, and `USleep()` over blocking operating-system
  waits;
- keep work bounded so one task does not occupy a scheduler processor for an
  unbounded period;
- do not block on a future that is expected to run on the same constrained
  scheduler pool.

Outside a coroutine, the sleep helpers fall back to thread yield or thread
sleep.

## Shutdown and failure

- Wait for futures that carry required output before calling
  `cyber::Clear()`.
- A future whose queued task is cancelled during shutdown can become ready
  with a broken-promise exception.
- Running work is not forcibly and safely cancelled by this API. Application
  code must use bounded work and explicit coordination.
- `Async()` is not durable job storage. It does not recover work after a
  process crash.

## Verify

The repository tests cover free functions, arguments, shared inputs, member
functions, waiting on futures, and cancellation of accepted but unexecuted
tasks:

```bash
bazel test --config=ci //cyber/task:task_test
```

## Source references

- [Task API](https://github.com/wheelos/core/blob/main/cyber/task/task.h)
- [Task tests](https://github.com/wheelos/core/blob/main/cyber/task/task_test.cc)
- [Coroutine terminology](../doxy-docs/source/terms.md)

## Next

- [Delivery semantics](../reference/delivery-semantics.md)
- [Scheduler strategy](../guides/operations/scheduler.md)
- [Performance testing](../validation/performance.md)

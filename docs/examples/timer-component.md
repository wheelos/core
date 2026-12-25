# Timer component example

The first runnable example is the
[Quick Start](../getting-started/quickstart.md). Use that page for the complete
container, build, activation, start, expected log, and stop procedure.

This example verifies that:

- the `//:core` development runtime builds;
- `mainboard` loads a component shared library declared by a DAG;
- a timer-triggered `Proc()` runs without an external publisher;
- the component publishes on `/carstatus/channel`.

The timer fires every 10 ms. The component has no native `main()` entry point;
`cyber_launch` starts the DAG through `mainboard`.

## Source

- [Component implementation](https://github.com/wheelos/core/blob/main/examples/components/timer_component_example/timer_component_example.cc)
- [DAG](https://github.com/wheelos/core/blob/main/examples/components/timer_component_example/timer.dag)
- [Launch file](https://github.com/wheelos/core/blob/main/examples/components/timer_component_example/timer.launch)
- [Component development guide](../development/component-development.md)

## Next

Continue with [C++ publish/subscribe](cpp-pubsub.md) to observe messages moving
between two processes.

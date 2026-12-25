# Component model

A component is a loadable class managed by `mainboard`. It has initialization
and processing callbacks, but no `main()` function. A DAG names the component
class, its library, and its trigger configuration.

## Timer and message triggers

WheelOS Core provides two primary component forms:

| Type | `Proc()` runs when |
| --- | --- |
| Timer component | A configured interval expires. |
| Message-triggered component | Every input reader has received a message. |

The simplest component is a timer component: it needs no publisher, device, or
external input. Use the [timer component example](../examples/timer-component.md)
for the first validation.

Message-triggered components declare one or more typed inputs. The callback
receives one message per input, in the same order as the component template.
The [common component example](../examples/common-component.md) waits for two
channels and therefore requires two writers.

## From source to a running component

A component normally has four pieces:

1. A shared library containing the component implementation and registration.
2. A DAG identifying the library, registered class, and trigger configuration.
3. A `runtime_module` declaration that contributes the library and DAG to a
   runtime.
4. An application `runtime_product` that selects the module.

A launch file is optional when one DAG is sufficient. Add it when one command
must start and stop several processes.

The development guide for [creating a component](../development/component-development.md)
shows the complete build and run sequence.

## Lifecycle

`mainboard` loads the component and calls:

1. `Init()` once during startup.
2. `Proc()` for each configured trigger.
3. Shutdown when the process receives an orderly termination signal.

Return a successful initialization result before starting work. Keep callback
work bounded so one slow `Proc()` call does not delay later triggers.

## Verify a new component

A useful component validation answers four questions:

- `cyber_launch` or `mainboard` successfully loads the component library.
- The configured class name matches the registered class.
- The expected log or output channel appears.
- Unloading or sending `Ctrl+C` exits without leaving the staging runtime in an
  inconsistent state.

See [runtime assembly](../reference/runtime-composition.md) for path rules,
module fields, and multi-module products.

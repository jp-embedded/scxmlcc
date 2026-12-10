[Home](https://github.com/jp-embedded/scxmlcc) | [Documentation](index.md) | [Latest Release](https://github.com/jp-embedded/scxmlcc/releases) | [scxmlgui](https://github.com/fmorbini/scxmlgui/) | [Scxml Editor](https://github.com/alexzhornyak/ScxmlEditor-Tutorial)
# Users Manual
## Current Status
All the following tags from the scxml standard are supported: `<scxml>`, `<state>`, `<parallel>`, `<transition>`, `<initial>`, `<final>`, `<onentry>`, `<onexit>`, `<raise>`, `<log>`, `<assign>`, `<script>`, `<datamodel>`, `<data>`. For some tags, not all attributes may be supported. See below for further description.
  
## Core Constructs
This is a description of the supported core constructs and attributes from the scxml standard.
### State Machine (`<scxml>`)
The top-level wrapper element. The actual state machine consists of its children.

#### Attributes
##### `name`
Specifies the name of the state machine. This name will be used for the class name of the generated state machine code. If omitted, the filename will be used as name.

##### `initial`
The id of the initial state(s) for the scxml document. If not specified, the default initial state is the first child state in document order.

If multiple states are specified, any two of them must have a `<parallel>` state as their nearest common ancestor and they must not be descendants of each other.

If not all children of a `<paralel>` state is included, the remaining children will enter their initial state.

##### `xmlns`
This attribute is required and must be `"http://www.w3.org/2005/07/scxml"`.

##### `version`
This attribute is required and must be `"1.0"`

##### `datamodel`
Use `datamodel="cplusplus"` to indicate that the document contains C++ expressions or statements. Use `"null"` or omit the attribute for a chart that does not need inline data or C++ code. scxmlcc warns about other values but does not use this attribute to select a language or enforce data-model restrictions. See [Data Models](#data-models).

##### `binding`
This attribute is currently ignored. Only `"early"` binding is currently supported, which means all data model objects are constructed when the state machine is constructed.

#### Valid Children

- [`<state>`](user-manual.md#state-state)
- [`<parallel>`](user-manual.md#parallel-state-parallel)
- [`<final>`](user-manual.md#final-state-final)
- [`<datamodel>`](user-manual.md#data-model-datamodel)
- [`<script>`](#script-script)

#### Example
```
<scxml initial="hello" version="1.0" xmlns="http://www.w3.org/2005/07/scxml">
 ...
</scxml>
```

### State (`<state>`)
This element represents a state in the state machine. A state can hold child states to form a hierarchical state machine.

A state may specify either an `initial` attribute or an `<initial>` child element, but not both. If none of them are present, the state's first child state in document order is used as inital state.

If the state has any child states, any transition which takes this state as its target will result in the state machine also taking the transition to its inital state. 

#### Attributes

##### `id`
An identifier for the state. This attribute is required.

##### `initial`
The id of the default initial state (or states) for this state. Alternatively, the initial state can be set with the `<initial>` child.

The initial state(s) specified must be descendant(s) of the containing `<state>`.

If multiple states are specified, any two of them must have a `<parallel>` state as their nearest common ancestor and they must not be descendants of each other.

If not all children of a `<paralel>` state is included, the remaining children will enter their initial state.

#### Valid Children
- [`<onentry>`](user-manual.md#enter-action-onentry)
- [`<onexit>`](user-manual.md#exit-action-onexit)
- [`<transition>`](user-manual.md#transition-transition)
- [`<initial>`](user-manual.md#initial-initial)
- [`<state>`](user-manual.md#state-state)
- [`<parallel>`](user-manual.md#parallel-state-parallel)
- [`<final>`](user-manual.md#final-state-final)
- [`<datamodel>`](user-manual.md#data-model-datamodel)

#### Example
```
<state id="active" initial="collect_coins">
  ...
</state>
```

### Parallel State (`<parallel>`)

This construct is currently only partially implemented. Also, other constructs may currently not work correctly in combination with parallel states.

Parallel machines maintain a list of active states and select transitions across those states before executing them. See [Parallel-region scaling](#parallel-region-scaling) for how dispatch time changes as regions are added.

The `<parallel>` element encapsulates a set of child states which are simultaneously active.

Generated machines store the active states and any siblings being entered in
fixed-capacity lists sized from the chart. These lists do not allocate from
the heap. `model.cur_state` still supports indexing, iteration, and `size()`,
but it is no longer a `std::vector`. Event queues are separate and still use
the supplied `std::pmr::memory_resource` in C++17 mode. Their capacity is not
inferred from the chart. This is not a general no-heap guarantee: model strings
can allocate during construction, and string events, tracing, and user code
may allocate separately.

#### Attributes

##### `id`
An identifier for the state. This attribute is required.

#### Valid Children
- [`<onentry>`](user-manual.md#enter-action-onentry)
- [`<onexit>`](user-manual.md#exit-action-onexit)
- [`<transition>`](user-manual.md#transition-transition)
- [`<state>`](user-manual.md#state-state)
- [`<parallel>`](user-manual.md#parallel-state-parallel)

#### Example
```
<parallel id="s11p1">
  ...
</parallel>

```
### Transition (`<transition>`)
This element specifies transitions between states. The transitions are triggered by events, They may contain execute conditions and executeable content.

The source state of the transition is the state in which the transition is a child of.

When a transition is executed, the current state and its parents are exited up to the nearest common ancestor of the current state and the transition target. Then, all states are entered from the ancestor to the transition's target.

If a parallel state is exited, the other parallel state's children are exited also.

At least one of the attributes `event`, `cond` or `target` must be specified.

If multiple transitions may be triggered by an event, one of these transitions are proiritized. If T1 and T2 are two conflicting transitions and their condition evaluates to true, T1 is prioritized if T1's source state is a descendant of T2's source state. Otherwise they are prioritized in document order.

#### Attributes

##### `event`
A space-separated list of event descriptors. For example, `event="start resume"` allows either event to trigger the same transition, with the same inline `cond` and executable content. Omit `event` for an eventless transition.

Dots separate tokens in an event name. A descriptor such as `door` can match `door.open`, but not `doorbell`. A trailing `.*` is removed, so `door.*` behaves like `door`, including matching `door` itself. This is not general glob matching.

- **C++ event dispatch:** Pass a generated member pointer, for example `machine.dispatch(&sc_alarm::state::event_door_open)` if the chart defines that event. Generated handlers can fall back to shorter dotted prefixes. A standalone `*` transition can catch a generated event that falls through to the wildcard handler.
- **String dispatch (`--stringevents`):** `machine.dispatch("door.open")` looks up the exact name first, then removes trailing dot-separated tokens until it finds a generated handler. If no prefix is known, it checks eventless transitions instead of dispatching to `*`.

##### `cond`
A C++ expression that must evaluate to true for the transition to be taken. See [The `cplusplus` datamodel](#the-cplusplus-datamodel) for examples.


##### `target`
The id of the state to transition to.

##### `type`
Can be `"internal"` or `"external"`. If omitted, the type is external. If the type is internal and the target state is a descendant of the transitions source state, the transition will not exit and re-enter its source state, while an external one will. Internal transitions are useful for initial transitions as a child of [`<initial>`](user-manual.md#initial-initial)

#### Valid Children
- [`<raise>`](user-manual.md#raise-raise)
- [`<log>`](user-manual.md#log-log)
- [`<script>`](user-manual.md#script-script)
- [`<assign>`](user-manual.md#assign-assign)

#### Example
```
<transition event="cancel" target="coin_return">
  ...
</transition>
```

#### Custom Actions and Conditions

The transition's executable content can also be defined in C++ code instead of the scxml document, so the state machine and it's actions can be seperated. To do this the transition must not contain executable content in the scxml document.

Transition actions are implemented in a `transition_actions` template inside the state machine class. This template can be specialized for each transition to implement custom actions. If the state machine is called `sc`, a transition action can be specialized like this in the C++ file that includes the generated state machine:

```
template<> void sc::transition_actions<E, S, D>::enter(sc::data_model &m)	{ ... }
```
Where `E` is the event, `S` is the source state, `D` is the destination state. `D` is omitted if the transition has no target.

The event is a member method in the sc::state struct, and the states are structs defined in the sc class. The data model is passed in the `m` parameter so the data model can be accessed.

So, for example. This is for a transition without target:
```
template<> void sc::transition_actions<&sc::state::event_timer, sc::state_on>::enter(sc::data_model &m)
{
        ++m.user->timer;
}
```

Custom transition conditions can be made the same way by specializing this template:
```
template<> bool sc::transition_actions<E, S, D>::condition(sc::data_model &m) { ... }
```
Where `E` is the event, `S` is the source state, `D` is the destination state. `D` is omitted if the transition has no target.

For an eventless transition, use `&sc::state::unconditional` as `E`. Despite its name, this member identifies the absence of an event; the condition is still evaluated.

For example:
```
template<> bool sc::transition_actions<&sc::state::unconditional, sc::state_on, sc::state_off>::condition(sc::data_model &m)
{
        return m.user->timer >= 5;
}
```

### Initial (`<initial>`)
This element represents the default initial state for a <state> element.

Note that the child transition must not contain `cond` or `event` attributes, and must specify a `target` whose value is state(s) consisting solely of descendants of the containing state.

#### Attributes
None.

#### Valid Children
- [`<transition>`](user-manual.md#transition-transition)

#### Example
```
<initial>
  ...
</initial>
```

### Final State (`<final>`)
`<final>` represents a final state of the state machine.

When a final state is entered, a `done.state.ID` event is raised, where ID is the id of the parent state. If this parent state is a child of a `<parallel>` element, and all of the `<parallel>`'s other children are also in final states, a `done.state.ID` event is raised where ID is the id of the `<parallel>` element.

If the entered final state is a child of the `<scxml>` element, the state machine must terminate. This is currently not implemented.

#### Attributes

##### `id`
An identifier for the state. This attribute is optional.

#### Valid Children
- [`<onentry>`](user-manual.md#enter-action-onentry)
- [`<onexit>`](user-manual.md#exit-action-onexit)

#### Example
```
<final id="dispense_coke">
  ...
</final>
```

### Enter Action (`<onentry>`)
A wrapper element containing executable content to be executed when the state is entered

#### Attributes
None

#### Valid Children
- [`<raise>`](user-manual.md#raise-raise)
- [`<log>`](user-manual.md#log-log)
- [`<script>`](user-manual.md#script-script)
- [`<assign>`](user-manual.md#assign-assign)

#### Example
```
<onentry>
  <raise event="foo"/>
  <raise event="bar"/>
</onentry>
```

#### Custom Enter Action
A state's entry action can also be defined in C++ code instead of the scxml document, so the state machine and it's actions can be seperated. To do this the enter action must not contain executable content in the scxml document.

Entry actions are implemented in a `state_actions` template inside the state machine class. This template can be specialized for each state to implement custom actions. If the state machine is called `sc`, an entry action can be specialized like this in the C++ file that includes the generated state machine:
```
template<> void sc::state_actions<S>::enter(sc::data_model &m) { ... }
```
Where S is the state.

For example:
```
template<> void sc::state_actions<sc::state_hello>::enter(sc::data_model &m)
{
        cout << "enter hello" << endl;
}
```

### Exit Action (`<onexit>`)
A wrapper element containing executable content to be executed when the state is exited.

#### Attributes
None

#### Valid Children
- [`<raise>`](user-manual.md#raise-raise)
- [`<log>`](user-manual.md#log-log)
- [`<script>`](user-manual.md#script-script)
- [`<assign>`](user-manual.md#assign-assign)

#### Example
```
<onexit>
  <raise event="foo"/>
  <raise event="bar"/>
</onexit>
```

#### Custom Exit Action
A state's exit action can also be defined in C++ code instead of the scxml document, so the state machine and it's actions can be seperated. To do this the exit action must not contain executable content in the scxml document.

Exit actions are implemented in a `state_actions` template inside the state machine class. This template can be specialized for each state to implement custom actions. If the state machine is called `sc`, an exit action can be specialized like this in the C++ file that includes the generated state machine:
```
template<> void sc::state_actions<S>::exit(sc::data_model &m) { ... }
```
Where S is the state.

For example:
```
template<> void sc::state_actions<sc::state_hello>::exit(sc::data_model &m)
{
        cout << "exit hello" << endl;
}
```


## Executable Content
Executable content allows the state machine to do things. It provides the hooks that allow an SCXML session to modify its data model and interact with external entities. Executable content consists of actions that are performed as part of taking transitions. In particular, executable content occurs inside [`<onentry>`](user-manual.md#enter-action-onentry) and [`<onexit>`](user-manual.md#exit-action-onexit) elements as well as inside transitions. When the state machine takes a transition, it executes the [`<onexit>`](user-manual.md#exit-action-onexit) executable content in the states it is leaving, followed by the content in the transition, followed by the [`<onentry>`](user-manual.md#enter-action-onentry) content in the states it is entering.

### Raise (`<raise>`)
The `<raise>` element raises an event in the current SCXML session. Note that the event will not be processed until the current block of executable content has completed and all events that are already in the internal event queue have been processed.

#### attributes

##### event
Specifies the name of the event. This attribute is required.

#### Valid Children
None.

#### Example
```
<raise event="foo"/>
```

### Log (`<log>`)
Allows the state machine to generate a logging message. In the generated code these messages are send to std::clog.

#### attributes

##### label
An optional label. If specified, the log message is prefixed with `[L]`, where L is the label.

##### expr
The literal message to log, not a C++ expression. Use a [`<script>`](#script-script) to log computed values.

#### Valid Children
None.

#### Example
```xml
<log expr="leaving s1"/>
```

### Script (`<script>`)
Put C++ statements in the body of `<script>` inside `<onentry>`, `<onexit>`, or `<transition>`. The statements run when the enclosing action runs and can refer to [data members](#data-data) by name. Use XML escapes for characters such as `<` and `&`, or put the code inside a CDATA section.

```xml
<onentry>
  <script><![CDATA[
    if (count < 10) {
      ++count;
    }
  ]]></script>
</onentry>
```

A `<script>` directly under `<scxml>` is emitted near the top of the generated header, before the state machine class and before any namespace specified with `--namespace`. Use it for includes and declarations, not for actions that should run when the machine starts. For example, `<script>#include &lt;string&gt;</script>` makes `std::string` available to the generated code. Loading external scripts with `src` is not supported.

### Assign (`<assign>`)
Assign a C++ expression (`expr`) to a writable C++ location (`location`). Both attributes are needed to generate a valid assignment, and the element does not take child content.

```xml
<assign location="count" expr="count + 1"/>
```

This generates `count = count + 1;` in the enclosing action.

## Data Model and Data Manipulation
Each generated machine instance has a `data_model` object, available as `machine.model`. Declare fields in SCXML with `<datamodel>`, change them with `<assign>` or `<script>`, and test them in transition conditions. If you keep your application data in C++ instead, pass a `user_model` to the machine constructor.

### Data Model (`<datamodel>`)
Groups declarations for the generated `data_model`. Prefer a single `<datamodel>` directly under `<scxml>`, before the state definitions. Declarations inside `<state>` are also added to the same machine-wide model; they are not local to the state. Members are initialized when the machine is constructed, not when a state is entered or re-entered.

#### Attributes
None.

#### Valid Children
- [`<data>`](#data-data)

#### Example
```xml
<scxml xmlns="http://www.w3.org/2005/07/scxml" version="1.0"
       name="counter" datamodel="cplusplus" initial="ready">
  <datamodel>
    <data id="count" expr="0"/>
    <data id="bool enabled" expr="true"/>
  </datamodel>
  <state id="ready">
    <transition event="tick" cond="enabled &amp;&amp; count &lt; 10">
      <assign location="count" expr="count + 1"/>
    </transition>
  </state>
</scxml>
```

### Data (`<data>`)

Declares one C++ member. It does not take child content.

- `id` is required. A plain name such as `count` declares an `int`. To specify another type, use `id="TYPE NAME"`, for example `id="bool enabled"`. scxmlcc splits this value at the first space, so use a type alias if the type spelling needs spaces. For a custom type, put its header include in a top-level [`<script>`](#script-script), so the type is defined before the generated class.
- `expr` is an optional C++ initializer passed to the member's constructor. Provide it for scalar fields such as `int` and `bool` that you intend to read before assigning a value; the generator does not initialize them automatically. Loading initial values from `src` or from element content is not supported.

## Data Models
### The `null` datamodel
Use this convention for a chart that describes states and transitions without declaring SCXML data or embedding C++ expressions. You can still attach custom C++ actions and conditions. To share application data with those callbacks, define the generated class's nested `user_model` type, pass a pointer to an instance at construction, and access it as `m.user` in the callbacks. Keep the pointed-to object alive for as long as the machine uses it. See the [Timer Switch example](getting-started.md#timer-switch).

### The `cplusplus` datamodel
Use this convention for a chart that embeds C++. Conditions, assignments, and scripts are compiled as part of the generated header, not interpreted at runtime. Refer to `<data>` members by name, as in `cond="enabled"`. To test whether a state is active, use a condition such as `cond="In('closed')"`, as in the [parallel microwave example](../src/examples/microwave-02-cplusplus.scxml). In C++, use `machine.model.In<Machine::state_closed>()` (where `Machine` is the generated class); `get_state<T>()` returns the object for a particular state, not the current active state.

## Invoking scxmlcc
```sh
scxmlcc [options] input.scxml
scxmlcc -i input.scxml -o output.h
```

The compiler takes one SCXML file and generates a C++ header. Without `-o`, it replaces the input filename's extension with `.h` and writes the result beside the input. For example, `scxmlcc hello_world.scxml` creates `hello_world.h`. Include the generated header in your application, construct the state machine, and call `init()` to enter its initial state. The default generated code targets C++17.

| Option | Effect |
| --- | --- |
| `-i`, `--input FILE` | Specify the input instead of supplying it positionally. |
| `-o`, `--output FILE` | Choose the output header path. |
| `-n`, `--namespace NAME` | Put the generated state machine in a C++ namespace. |
| `-s`, `--stringevents` | Enable `dispatch(name)` with an optional event payload. |
| `-t`, `--threadsafe` | Generate synchronized event-queue helpers and a dispatch loop. This does not make application data or callbacks thread-safe. |
| `-b`, `--baremetal` | Generate code without event queues for simple flat machines. Hierarchical, parallel, and final states are not supported in this mode. This option is incompatible with `--debug`, `--threadsafe`, and `--stringevents`; `<raise>` is ignored. |
| `--cpp14` | Target C++14 instead of C++17. Generated code uses Boost headers for features such as string event payloads. |
| `-d`, `--debug MODE` | Emit tracing code for `clog`, `scxmlgui`, or `scxmleditor`. See [Debugging](#debugging). |
| `-u`, `--ignore-unknown REGEX` | Suppress warnings for unknown XML element names that fully match the regular expression. It does not implement those elements. |
| `-h`, `--help` | Print usage and options. |
| `-v`, `--version` | Print version and copyright information. |

### Passing event data

With `--stringevents`, pass an optional payload as the second argument, for example `machine.dispatch("set_count", 3)`. Inline actions can read the original event name as `_event.name` and the payload as `_event.data`:

```xml
<transition event="set_count">
  <assign location="count" expr="std::any_cast&lt;int&gt;(_event.data)"/>
</transition>
```

This example expects an `int`; use `boost::any_cast` instead with `--cpp14`. Dispatch by C++ event member pointer does not accept a payload.

## Including scxmlcc in your makefile
Make the generated header a prerequisite of the source file's object target so it exists before compilation and changes to the SCXML trigger recompilation. This GNU Make example builds [`hello_world.cpp`](../src/examples/hello_world.cpp) and [`hello_world.scxml`](../src/examples/hello_world.scxml) from the same directory. Recipe lines start with a tab.

```makefile
SCXMLCC ?= scxmlcc
SCXMLCC_FLAGS ?=
CXXFLAGS += -std=c++17

hello_world: hello_world.o
	$(CXX) $(LDFLAGS) -o $@ $^ $(LDLIBS)

hello_world.o: hello_world.cpp hello_world.h
	$(CXX) $(CPPFLAGS) $(CXXFLAGS) -c $< -o $@

%.h: %.scxml
	$(SCXMLCC) $(SCXMLCC_FLAGS) -o $@ $<

.DELETE_ON_ERROR:
```

Run `make -j`, or `make -j SCXMLCC=../scxmlcc` if you are in `src/examples` and have built the compiler in `src`. For CMake integration, see the [Getting Started guide](getting-started.md#with-cmake).

## Debugging
Use `--debug clog` for human-readable traces, or `--debug scxmlgui` and `--debug scxmleditor` for traces in the formats expected by [scxmlgui](https://github.com/fmorbini/scxmlgui/) and [SCXML Editor](https://github.com/alexzhornyak/ScxmlEditor-Tutorial), respectively. The generated machine writes these traces to `std::clog`. Set `machine.model.debug = false` before `init()` to turn tracing off for an instance.

### Log output
When scxmlcc is invoked with the `--debug clog` option, the generated state machine will output to std::clog information about transitions taken and entered/exited states.

For example, if the examples/hello_wold.scxml is compiled with this option, it will generate the folowing log:
```
sc_hello_world: transition [initial] sc_hello_world::scxml -> sc_hello_world::state_hello
sc_hello_world: enter sc_hello_world::state_hello
sc_hello_world: transition [unconditional] sc_hello_world::state_hello -> sc_hello_world::state_world
sc_hello_world: exit sc_hello_world::state_hello
sc_hello_world: enter sc_hello_world::state_world
```

### Visual debugging with scxmlgui
scxmlcc can provide information to [scxmlgui](https://github.com/fmorbini/scxmlgui/) so this tool can visualise the active states and transitions taken. This is enabled with the `--debug scxmlgui` option.

From the scxmlgui tool, open the state machine you want to debug. you can enable the 'SCXML execution listener' from the Tools menu. Then you can connect your state machine to scxmlgui with a command like this (for linux)
```
./my_machine 2> >(nc localhost 1234)
```
Where `my_machine` is your state machine and `1234` is the tcp port to use. This port must match the port chosen in scxmlgui. This command redirects stderr to the tcp port where scxmlgui listens.



## Performance

The [performance harness](../performance-test/README.md) runs the same SCXML
charts and event sequences on scxmlcc, uSCXML, and Qt SCXML. It checks the
active states after each event before timing. The measured
interval includes processing each event until the machine is stable, but not
loading the chart, constructing the machine, warming up, or checking the states.

One run on an AMD Ryzen Threadripper PRO 7955WX (Ubuntu 24.04, GCC 13.3,
`-O3 -DNDEBUG`) produced these medians over seven samples of 50,000 trace cycles:

| Implementation | Flat switch (ns/event) | Equipment controller: 3 parallel regions (ns/event) |
| --- | ---: | ---: |
| scxmlcc (select-once parallel dispatch, default member pointers) | 10.2 | 35.7 |
| scxmlcc (select-once parallel dispatch, `--stringevents`) | 14.8 | 35.7 |
| uSCXML (`11013b76`, `large` interpreter) | 592.6 | 1,140.7 |
| uSCXML (`11013b76`, `fast` interpreter) | 600.6 | 1,089.3 |
| uSCXML (`11013b76`, generated ANSI C) | 44.5 | 140.0 |
| Qt SCXML 6.4.2 (runtime-loaded) | 2,902.6 | 3,290.7 |

The controller has three concurrently active regions: equipment control,
sensor monitoring, and communications monitoring. It exercises normal startup
and shutdown, a fault and recovery, and independent changes in the monitors.
In default scxmlcc mode, the runner resolves names to C++ member pointers
before timing. With `--stringevents`, the lookup is part of the measurement,
as it is for named-event dispatch in the other engines. uSCXML's generated C
runner uses a small host adapter to supply and match events. Qt's measurement
also includes its event-loop work, not just queue submission. These numbers
characterize the tested charts and APIs. The controller
measures one three-region workload, not how performance scales as regions are added.
See the [setup instructions](../performance-test/README.md#run-the-comparison),
then run `taskset -c 4 make -C performance-test run SAMPLES=7 CYCLES=50000`
(substitute a CPU available on your machine) to regenerate the summary and raw samples.

### Parallel-region scaling

The [scaling suite](../performance-test/README.md#parallel-region-dispatch-scaling)
generates charts with independent on/off regions. Each event changes either
one region (`toggle_one`) or every region (`toggle_all`). The first table
isolates the earlier dispatcher refactor by comparing the original dispatcher
(`5a7819a`) with select-once dispatch and vector storage (`5e40ae7`). Both
runs used the machine and optimization flags above, pinned to CPU 4, with
seven samples of 10,000 trace cycles per workload.

| Parallel regions | One reacts, before (ns/event) | One reacts, after | All react, before (ns/event) | All react, after |
| ---: | ---: | ---: | ---: | ---: |
| 2 | 217.6 | 22.3 | 423.4 | 25.9 |
| 4 | 449.6 | 39.4 | 1,638.4 | 40.1 |
| 8 | 911.6 | 94.8 | 6,476.7 | 172.2 |
| 16 | 1,802.4 | 206.6 | 25,534.5 | 368.6 |

The two workloads use different event sequences, so compare before and after
within each workload. These are local transitions within each region; transitions
that exit a parallel state still have more work to do. Reproduce the current
run with `taskset -c 4 make -C performance-test parallel`.

#### Fixed-capacity state storage

This separate comparison keeps the select-once dispatcher on both sides and
changes only how the active states and entering siblings are stored. The
`switch_config` workload alternates between two full-width parallel
configurations, exercising exits and sibling insertion. Times are median
ns/event over nine samples of 50,000 trace cycles on the same machine and CPU.

| Regions | One reacts: vector → array | All react: vector → array | Switch configurations: vector → array |
| ---: | ---: | ---: | ---: |
| 2 | 21.6 → 20.9 | 25.5 → 22.9 | 39.8 → 28.5 |
| 4 | 36.9 → 26.4 | 38.2 → 37.8 | 77.9 → 65.3 |
| 8 | 91.7 → 84.5 | 153.8 → 87.0 | 181.4 → 184.8 |
| 16 | 190.9 → 189.9 | 356.2 → 325.9 | 577.5 → 608.1 |

The change gives bounded storage, not a universal speedup. In a separate
four-leaf nested test, initialization and 64 switches with pointer dispatch
and fixed-buffer PMR queues went from **132 global allocation calls to zero**
after construction. `sizeof(machine)` rose from 272 to 288 bytes; this excludes
the event-queue buffer and the old vectors' heap storage. To reproduce the
timing run:

```sh
taskset -c 4 make -C performance-test parallel \
  PARALLEL_WORKLOADS='toggle_one toggle_all switch_config' \
  PARALLEL_SAMPLES=9 PARALLEL_CYCLES=50000
```

Set `SCXMLCC` to the compiler built from `5e40ae7` and use a separate `BUILD`
directory to repeat the vector baseline.

### Eventless stress tests

The upstream uSCXML **Transitions** and **LCCA** charts are separate runtime
stress tests. They measure repeated entries into `mark` over a fixed observation
window. Header generation and C++ compilation are setup, not part of the timed
measurement. Run `make -C performance-test stress`; use `STRESS_BUILD_TIMEOUT`
to adjust the separate setup safety limit (600 seconds per stage by default).

All six fixtures completed both before and after the parallel dispatch refactor.
Each sample used a five-second observation window on the machine above:

| Workload | Size | Before (`mark` entries/sec) | After (`mark` entries/sec) |
| --- | ---: | ---: | ---: |
| Transitions | 4 | 1,131,740 | 8,004,860 |
| Transitions | 16 | 111,611 | 660,032 |
| Transitions | 64 | 8,577 | 15,589 |
| LCCA | 4 | 163,080 | 2,535,220 |
| LCCA | 16 | 1,099 | 17,301 |
| LCCA | 64 | 5.13 | 112.21 |

These are deliberately extreme eventless workloads. The rates are not
comparable to the event dispatch measurements above.

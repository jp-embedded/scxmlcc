# Standalone SCXML conformance probes

This directory contains a small, isolated executable suite for selected
SCXML 1.0 transition/microstep behaviors. It is not a general conformance claim
or a replacement for the W3C implementation report/test suite. The fixtures
declare `datamodel="null"`; they use only literal `<log label="..."/>`
actions, event transitions, and state configuration. They deliberately avoid
expression evaluation and other data-model features.

Build the generator and run the probes with `make -C performance-test conformance`,
or use an existing generator with a separate output directory:

```sh
python3 performance-test/conformance/run.py \
  --scxmlcc /path/to/scxmlcc \
  --cxx c++ \
  --build /tmp/opencode/scxmlcc-conformance
```

Optional cached benchmark adapters can independently check state traces (not
action-log ordering):

```sh
python3 performance-test/conformance/run.py \
  --scxmlcc /path/to/scxmlcc \
  --cxx c++ \
  --build /tmp/opencode/scxmlcc-conformance \
  --uscxml /path/to/uscxml-large \
  --qt /path/to/qt
```

Each probe is generated and compiled in its own directory below `--build`.
The runner reports the expected and actual ordered log labels and active state
IDs for every phase. Any generation, compilation, execution, state, or action
ordering mismatch is a `FAIL` and returns nonzero. Optional reference adapters
use the existing performance-test benchmark protocol and likewise fail the
run if a state trace does not match.

All engines receive the same fixtures, including their label-only `<log>`
actions. The runner compares the labels, not engine-specific log formatting.

## Expected behavior

### `parallel_action_order.scxml`

`tick` enables a leaf-to-leaf sibling transition in each region. SCXML 1.0 §3.13 / Appendix D
requires all exits before any transition content, transition content in
document order, then entry actions in entry order. Appendix D's `exitOrder`
places descendants before ancestors and resolves ties in reverse document
order; `entryOrder` uses ancestors before descendants and document order.

Expected `tick` labels, in order:

```text
right_old_exit,
left_old_exit,
left_transition, right_transition,
left_next_entry, right_next_entry
```

The two `old`/`next` pairs are siblings, so only the two active leaves exit.
This isolates the key cross-region tie-break: exits in reverse document order,
then transition actions in document order, then entries in document order. The
`reset` event reverses those leaf moves and returns the machine to its initial
configuration, allowing the same state trace to be checked by the optional
reference adapters.

The GTest suite also dispatches `mixed`: one region takes a sibling transition
while the other enters a compound target and its nested default states. It
checks that the exits, actions, and entries still run in microstep order.

### `cross_region_internal_external.scxml`

The source is a compound `<state>` containing a two-region `<parallel>`. Each
transition targets a descendant in region A, so the complete target
configuration must also restore region B's default state. Under §3.13, an
internal transition to a descendant exits/re-enters the source's descendants
but not the source itself; the corresponding external transition additionally
exits and re-enters the source. The target state configuration is otherwise
the same.

Expected `internal_a2` and `internal_reset` traces do not include
`outer_exit`/`outer_entry`; expected `external_a2` and `external_reset` traces
include `outer_exit` before transition content and `outer_entry` before
descendant entry actions. Both transitions must exit/re-enter the parallel
descendants in the other region as part of the computed configuration. The
`both` transition lists its targets in reverse document order to verify that
entry still uses document order. The runner starts each case with a fresh instance. The
`*_reset` transitions are present to make cyclic traces for optional reference
adapters. The runner checks action order and exact active state sets for every
generated-probe phase.

## Interpreting results

The expected logs and configurations are encoded in `run.py` next to the
fixtures. Each invocation prints both sides and reports any mismatch as `FAIL`.
The regular CTest and Make suites also run these cases as GTests.
The optional uSCXML/Qt paths validate only state configuration through the
existing benchmark adapters; they do not establish matching `<log>` ordering.
Results apply only to these fixtures and the tested builds.

See [W3C SCXML §3.13](https://www.w3.org/TR/scxml/#SelectingTransitions) and
[Appendix D](https://www.w3.org/TR/scxml/#AlgorithmforSCXMLInterpretation) for
the required transition selection, exit sets, and execution order.

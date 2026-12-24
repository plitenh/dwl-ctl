# Decision planning

`dwl-decide` reads a schema-v2 OCR/MM result and sends the task goal plus
recognized elements to an OpenAI-compatible text endpoint. The default model is
`Qwen4-35B`.

The planner returns one of:

- `ready`: a validated action plan references existing element indexes.
- `respond`: an informational answer with no actions.
- `needs_clarification`: the target or intent is ambiguous.
- `no_action`: the goal is already satisfied.

Click and text-entry targets are mapped from their normalized box center into
the serialized screen dimensions. The result always includes
`review_required: true`. `dwl-decide` only writes a plan; it does not send
keyboard or pointer events.

The output contract is `result.schema.json`. Recognition text and labels are
treated as untrusted input to the model. The client rejects actions that refer
to missing elements or unsupported action types.

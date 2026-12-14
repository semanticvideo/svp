# Schema fixtures

Positive and negative examples for the JSON Schemas in `spec/schemas/`, as
SVP RC2 Section 27 rule 6 requires. Each folder is named after its schema:

```text
fixtures/schemas/<schema-name>/valid/*.json     MUST validate
fixtures/schemas/<schema-name>/invalid/*.json   MUST fail validation
```

`<schema-name>` matches `spec/schemas/<schema-name>.schema.json`. Each invalid
fixture breaks exactly one schema rule, named by its file name. The fixtures
use only the keywords that the validator's schema subset
(`packages/svp-validation/src/json_schema_subset.cpp`) enforces, so a fixture
classifies the same way there as under full JSON Schema 2020-12.

Schema rules cover record shape only. Cross-record rules, such as an
`embedding_ref` being present exactly when a voice status is `embedded`, a
chunk ID matching its boundary words, or a coverage `switch` being present
exactly when a category is `omitted_by_request`, belong to the validator and
its package fixtures.

The fixtures live here, not under `spec/schemas/`, because everything under
`spec/schemas/` is staged and installed as runtime resources.

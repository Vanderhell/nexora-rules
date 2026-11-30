<!-- SPDX-License-Identifier: Apache-2.0 -->

# Architecture — nexora-rules

Production target includes only core sources declared in CMake and public headers in `include/`. Tests, benchmarks, and experiments are separate optional targets. Context is caller-owned; private structures remain implementation details unless explicitly public.

Tracks binary feature co-occurrence to learn and evaluate implication and exclusion relationships and monitor associations.

See [API reference](API_REFERENCE.md), [contract](CONTRACT.md), and source for state representation and complexity drivers.

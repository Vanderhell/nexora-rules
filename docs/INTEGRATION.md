<!-- SPDX-License-Identifier: Apache-2.0 -->

# Integration — nexora-rules

```cmake
add_subdirectory(path/to/nexora-rules)
target_link_libraries(my_app PRIVATE nexora::rules)
```

The build target is `nexora::rules`. There is no mandatory sibling dependency. Tests, examples, benchmarks, and research are opt-in. Installed package name is `nexora-rules`. Manual integration compiles production source file(s) with the public include directory; header-only use is not promised.

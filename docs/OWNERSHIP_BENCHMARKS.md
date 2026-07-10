# Ownership 重构性能基线

`leisure_ownership_benchmarks` 用于观察所有权重构影响最大的三个 CPU 路径：

- 平衡 Scene 树的 update traversal。
- 带 Material 参数的 draw-call extraction。
- `ResourceManager::CreateProceduralMesh` 的 cache load-hit。

该工具不引入第三方 benchmark 框架，也不默认参与日常构建。建议使用 Release
配置，在同一台机器、相同编译器和相同参数下比较不同提交：

```sh
cmake -S . -B build-bench -DCMAKE_BUILD_TYPE=Release \
  -DLEISURE_BUILD_EXAMPLES=OFF \
  -DLEISURE_BUILD_TESTS=OFF \
  -DLEISURE_BUILD_BENCHMARKS=ON
cmake --build build-bench --target leisure_ownership_benchmarks -j
./build-bench/bin/leisure_ownership_benchmarks
```

可用参数：

```text
--nodes N
--scene-iterations N
--draw-iterations N
--cache-iterations N
--warmup N
```

输出包含总耗时、每个 node/resource operation 的 `ns/item` 和防止结果被优化掉的
checksum。Scene 与 material benchmark 使用 8 叉树，默认 4096 个 node；cache
benchmark 会先创建 `cube`，计时区间只测缓存命中。

结果用于同机回归分析，不设置跨机器的固定阈值。若 `ns/item` 明显回退，应结合
profile 判断是所有权模型、数据布局还是无关渲染逻辑变化，不应仅凭一次计时阻塞
提交。

glTF 的 GPU texture lifetime 使用现有 fixed-frame smoke runner 验证：

```sh
python3 tools/example_smoke_runner.py \
  --bin-dir build/bin \
  --artifact-dir build/test_artifacts/gltf_texture_smoke \
  --examples gltf_demo \
  --require-screenshot-variation
```

该命令检查进程正常退出、截图存在且不是纯 clear color，并验证 perf report schema。

1. 禁用运行时类型信息、异常功能：RTTI、Exceptions、dynamic_cast。
2. 优化 node.h 中的 API：
    a. 确认每个 node 对应一个 submesh 吗？不合理。
    b. CreateDrawCall 有必要放到 node 里吗？node 应该只表示层级。
    c. V, P 矩阵、Light 数据不应该由 Node 或 MeshRenderer 负责传给 shader。
    d. 
3. 
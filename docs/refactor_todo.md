1. 考虑到性能，禁用运行时类型信息、异常功能：RTTI、Exceptions、dynamic_cast。使用别的游戏引擎常见方式方式实现。
2. 优化 node.h 中的 API：
    a. 确认每个 node 对应一个 submesh 吗？不合理。一个 node 应该对应一个 MeshRenderer，这个 MeshRenderer 上可以挂多个材质，对应多个 submesh。一个三角网格的多个 submesh，共用一个 transform (position, scale, rotation)，应该用一个 Node 表示。可以参考 Unity 的实现。
    b. CreateDrawCall 有必要放到 node 里吗？node 应该只表示层级。应该由其他类或数据结构负责
    c. V, P 矩阵、Light 数据不应该由 Node 或 MeshRenderer 负责传给 shader。V,P, Light, Scene Fog, time 等内置的 uniforms，应该根据影响范围(全局、某个相机等)等有不同的更新频率，而不是同意有 node 跟新。如：V, P 是和具体的相机对应的，只需要相机的相关属性发生变化时才需要更新；Light 相关的 uniforms 是和具体的 Light 对应的，只有 Light 相关属性发生变化时，才需要更新；Scene Fog 和 time 是场景级的，影响所有物体，只有场景中相关属性变化时，才需要更新相应 uniforms。且 Node, Camera, Light, Scene 等类，表示节点或组件，不应该负责 unforms 的更新和上传。应该由 Renderer 或 别的数据结构负责 uniforms 的上传或更新。可以参考别的成熟游戏引擎的实现方案。
    d. example 和业务代码中尽量不要出现 SetRenderCallback。应该用别的方式实现。
3. example 中专有的(非引擎级的) shader 等资产不应该作为 engine 资产对外分发。应该放到 example 目录下的特定子目录下。
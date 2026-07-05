大量使用 std::shared_ptr 是否合理？一般商业游戏引擎是不是会尽量避免用 std::shared_ptr，因为它可能会造成 cache miss，cache line 相关？一般用什么方法解决这个问题或者说替代方案是什么？

**结论：大量、默认式使用 `std::shared_ptr` 通常不合理；在游戏引擎里尤其不该把它当成“安全版裸指针”。**
它适合表达“确实存在多个独立 owner，且最后一个 owner 负责释放”的场景。它不适合用来表达“我只是想引用一下这个对象”“我不知道谁拥有它”“先 shared_ptr 再说”。商业游戏引擎一般会在热路径里避免 `std::shared_ptr` 或等价的共享所有权指针，但并不是完全不用引用计数，而是会更严格地区分 **ownership、observation、lifetime domain、handle**。

## `std::shared_ptr` 的成本主要在哪里？

`std::shared_ptr` 的语义是共享所有权：最后一个 owner 负责销毁对象；C++ 标准草案也明确了这种 shared ownership 语义。([eel.is][1]) 问题是，为了实现这个语义，常见实现需要维护一个 control block，里面有强引用计数、弱引用计数、deleter、allocator 等元数据。微软 STL 文章也把普通 `shared_ptr` 描述为两个指针：一个 stored pointer，一个 control block pointer。([Microsoft for Developers][2])

性能成本一般来自这几类：

**第一，额外内存与间接访问。**
64 位下一个 `shared_ptr` 通常是两个指针大小，而不是一个指针。对象本身和 control block 可能是两块堆内存；`std::make_shared` / `std::allocate_shared` 通常可以把对象和控制信息合并到一次分配里，标准也建议这些函数不超过一次内存分配。([eel.is][1]) 但即使用 `make_shared`，引用计数元数据仍然存在。

**第二，拷贝/析构会改引用计数。**
`shared_ptr` 的普通解引用通常不需要改引用计数；真正贵的是复制、赋值、reset、析构、从 `weak_ptr::lock()` 提升等操作。也就是说：

```cpp
void f(const std::shared_ptr<Foo>& p)
{
    p->Update(); // 通常不改 ref count
}

void g(std::shared_ptr<Foo> p)
{
    p->Update(); // 调用 g 时会发生一次 shared_ptr 拷贝，通常要改 ref count
}
```

所以“`shared_ptr->` 每次访问都很慢”这个说法不准确；更准确的是：**频繁复制和销毁 `shared_ptr` 很容易慢。**

**第三，引用计数更新会触碰共享 cache line。**
在多线程下，如果多个线程频繁复制/释放指向同一对象的 `shared_ptr`，强引用计数所在的 cache line 会在核心之间来回失效、迁移。这不只是普通 cache miss，而是 cache coherence traffic。即使引用计数操作使用 relaxed atomic，原子 RMW 也会比普通整数加减重得多。C++ 标准规定 `shared_ptr` 成员函数在数据竞争意义上不访问其所指对象，并且 `use_count()` 在多线程影响下可能只是近似结果，这背后正是因为控制块需要支持跨不同 `shared_ptr` 对象的并发引用管理。([eel.is][1])

**第四，生命周期变得不确定。**
游戏引擎通常希望资源释放发生在明确阶段：关卡卸载、帧结束、render graph pass 结束、streaming budget 调整、resource manager 回收等。`shared_ptr` 的“最后一个人走的时候释放”在工程上很方便，但在实时系统里可能造成不可预测的释放时机、析构位置、锁竞争、GPU resource 延迟释放等问题。

## 商业游戏引擎会避免 `std::shared_ptr` 吗？

**会避免“到处用”，尤其是 hot path。**
但更准确地说，商业引擎通常避免的是 **不受控的共享所有权模型**，而不是单纯讨厌 `std::shared_ptr` 这个类。

Unreal 是一个很好的公开例子。Epic 文档说 Unreal 有自己的 Smart Pointer Library，包括 shared、weak、unique、non-null shared reference；但这些不能用于 `UObject`，因为 `UObject` 使用另一套更适合游戏代码的内存跟踪系统。([Epic Games Developers][3]) Epic 文档还明确说，智能指针适合高层系统、资源管理或工具编程，但某些智能指针比裸 C++ 指针慢，因此在渲染等低层引擎代码中用处较小；文档同时列出创建/复制智能指针有额外开销、维护引用计数增加周期、部分智能指针占用更多内存、某些路径可能有额外堆分配等缺点。([Epic Games Developers][3])

Unreal 对 `UObject` 的指针选择也体现了这种分层：短期局部引用用 `T*`，持久且需要 GC/序列化/复制的 `UObject` 引用用 `TObjectPtr<T>`，可能失效的非 owning 引用用 `TWeakObjectPtr<T>`，非 `UObject` 侧需要强持有时才用 `TStrongObjectPtr<T>`。([Epic Games Developers][4]) 这就是典型引擎思路：**不是“所有地方都智能指针化”，而是按生命周期语义选工具。**

## 一般替代方案是什么？

### 1. 单一 owner：`std::unique_ptr`、对象成员、容器持有

能单一拥有就不要 shared ownership。

```cpp
class World {
    std::vector<std::unique_ptr<System>> systems;
};
```

或者更好，如果对象可移动、无需多态、数量大：

```cpp
std::vector<Component> components;
```

连续存储通常比 `vector<shared_ptr<Component>>` 对 cache 友好得多。C++ Core Guidelines 也建议：只有需要共享所有权时才用 `shared_ptr`，否则优先 `unique_ptr`；裸指针和裸引用一般表达非 owning 关系。([C++ 标准委员会][5])

### 2. 非 owning 引用：`T*`、`T&`、`not_null<T*>`、`std::span`

很多 `shared_ptr` 的滥用来自这个需求：

> “这个函数需要访问对象，但不拥有它。”

这种情况下参数通常应该是：

```cpp
void Draw(const Mesh& mesh);
void Update(Actor& actor);
void MaybeUse(Texture* texture); // 可空
```

而不是：

```cpp
void Draw(std::shared_ptr<Mesh> mesh); // 暗示 Draw 参与 ownership
```

Core Guidelines 对这点说得很直接：智能指针参数应该只在需要表达生命周期语义时使用；如果函数只是使用对象，建议用 `T*` 或 `T&`。([C++ 标准委员会][5])

### 3. Handle / ID / generation index

这是引擎里非常常见的替代方案。对象由 manager、pool、registry 拥有，外部只拿 handle：

```cpp
struct TextureHandle {
    uint32_t index;
    uint32_t generation;
};

class TextureManager {
public:
    TextureHandle Load(...);
    Texture* Get(TextureHandle h); // generation mismatch => invalid
    void Release(TextureHandle h);
};
```

好处是：

对象生命周期集中管理；
handle 可以序列化、跨线程传递、放进组件数据；
可以检测悬空引用；
内部可以用数组、pool、SoA、free list；
热路径不用改引用计数。

实体系统通常也是这个方向：entity ID + component storage，而不是 `shared_ptr<Entity>` 到处飞。

### 4. Arena / pool / frame allocator / bulk lifetime

很多游戏对象并不需要“最后一个引用释放时销毁”，而是属于某个生命周期域：

```text
Frame lifetime      -> frame allocator
Level lifetime      -> level arena
Match lifetime      -> match arena
Render pass lifetime -> render graph allocator
Asset lifetime      -> resource manager
```

这种情况下，bulk free 比每个对象单独 `new/delete` 或 `shared_ptr` 自动释放更可控、更 cache-friendly，也更容易做内存统计和平台调优。

### 5. Intrusive ref count / COM-style pointer / 自定义 shared pointer

如果确实需要引用计数，很多引擎会用自定义方案，而不是无条件用 `std::shared_ptr`：

```cpp
class Resource {
public:
    void AddRef();
    void Release();
private:
    std::atomic<uint32_t> refCount;
};
```

然后配一个 `IntrusivePtr<Resource>`。

EA 的 EASTL 就有 `intrusive_ptr`，它要求对象提供 `AddRef` / `Release` 或等价函数；其实现本身只存一个对象指针，并在构造、复制、析构时调用引用计数函数。([GitHub][6]) COM / DirectX 生态也常用类似模型，Microsoft 的 `ComPtr` 会维护底层 COM 接口的引用计数，并在引用计数归零时释放接口。([Microsoft Learn][7])

intrusive ref count 的优势是：

对象和 ref count 在一起，少一个 control block；
指针对象可以只有一个指针大小；
可以选择 atomic 或 non-atomic；
可以接入引擎 allocator、leak tracker、debug name、资源系统；
更适合已有 AddRef/Release API，比如 COM、图形资源、引擎资源对象。

缺点是侵入类型定义，仍然有引用计数开销，也仍然可能产生引用环。EASTL 的注释也专门提醒 intrusive pointer 成员之间可能形成互相引用，导致对象永远析构不了。([GitHub][6])

### 6. Weak reference / observer handle

如果只是缓存一个“可能还活着”的对象，不应该强行 shared-own。可以用：

```cpp
std::weak_ptr<T>
TWeakObjectPtr<T>
WeakHandle<T>
Entity
ResourceHandle
```

Unreal 文档里 `TWeakObjectPtr<T>` 就是用于“非 owning reference or cache to a UObject that may be destroyed at any point”。([Epic Games Developers][4])

## 实践上的判断标准

可以用 `std::shared_ptr` 的情况：

```text
多个系统确实共同拥有对象；
对象生命周期无法自然归属于某个 manager；
异步任务/lambda 需要临时 pin 住对象；
工具链、编辑器、资源导入器、非热路径；
原型阶段，正确性比性能重要；
API 边界需要 shared ownership。
```

应该避免的情况：

```text
每帧大量遍历的 Entity / Component；
渲染提交、动画、物理、AI tick 热路径；
只是函数参数传递；
只是表达“可能为空”；
为了避免思考 ownership；
对象本来可以由 World/Scene/ResourceManager 明确拥有；
跨线程高频复制同一个 shared_ptr；
大量小对象各自 shared_ptr 分配。
```

## 比较推荐的引擎代码风格

一个常见模式是：

```cpp
// 资源系统拥有对象
class ResourceManager {
public:
    MeshHandle LoadMesh(std::string_view path);
    Mesh* Get(MeshHandle handle); // non-owning, may return nullptr
private:
    Pool<Mesh> meshes;
};

// 系统之间传 handle
struct MeshRenderer {
    MeshHandle mesh;
};

// 热路径中解析为裸引用或指针
void Render(ResourceManager& resources, const MeshRenderer& r)
{
    Mesh* mesh = resources.Get(r.mesh);
    if (!mesh) return;

    DrawMesh(*mesh); // DrawMesh 不拥有 mesh
}
```

这比下面这种更像游戏引擎代码：

```cpp
struct MeshRenderer {
    std::shared_ptr<Mesh> mesh;
};

void Render(const MeshRenderer& r)
{
    DrawMesh(*r.mesh);
}
```

后者看起来省事，但它把资源生命周期分散到了所有持有者手里。长期看，资源卸载、streaming、热重载、内存预算、GPU 延迟销毁都会变得更难控。

## 最简规则

**`shared_ptr` 不是“更安全的指针”，它是“共享所有权”的建模工具。**

在游戏引擎里更常见的设计是：

```text
owner:        unique_ptr / manager / pool / arena / GC system
observer:     T* / T& / not_null<T*> / span / weak handle
identity:     handle / entity id / generation index
rare sharing: shared_ptr / intrusive_ptr / custom ref-counted ptr
```

所以你的直觉基本是对的：商业游戏引擎通常会避免在性能敏感路径大量使用 `std::shared_ptr`。但原因不只是“cache miss”，而是 **额外控制块、引用计数更新、原子/同步成本、cache line 抖动、分散的堆分配、不可预测生命周期** 共同导致它不适合作为默认对象关系模型。

[1]: https://eel.is/c%2B%2Bdraft/util.smartptr.shared "[util.smartptr.shared]"
[2]: https://devblogs.microsoft.com/oldnewthing/20241219-00/?p=110663 "Inside STL: The atomic shared_ptr - The Old New Thing"
[3]: https://dev.epicgames.com/documentation/unreal-engine/smart-pointers-in-unreal-engine "Smart Pointers in Unreal Engine | Unreal Engine 5.8 Documentation | Epic Developer Community"
[4]: https://dev.epicgames.com/documentation/unreal-engine/object-pointers-in-unreal-engine "Object Pointers in Unreal Engine | Unreal Engine 5.8 Documentation | Epic Developer Community"
[5]: https://isocpp.github.io/CppCoreGuidelines/CppCoreGuidelines "C++ Core Guidelines"
[6]: https://github.com/electronicarts/EASTL/blob/master/include/EASTL/intrusive_ptr.h "EASTL/include/EASTL/intrusive_ptr.h at master · electronicarts/EASTL · GitHub"
[7]: https://learn.microsoft.com/en-us/cpp/cppcx/wrl/comptr-class?view=msvc-170&utm_source=chatgpt.com "ComPtr Class"

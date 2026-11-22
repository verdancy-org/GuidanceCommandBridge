# GuidanceCommandBridge

`guidance_light` → `shared_command` 的映射：把检测矩形的像素坐标换成以画面中心为原点
的归一化误差（`MakeVisionCommand`，在 `GuidanceLightTypes` 里），每帧一条。

## 为什么是模块

这一段原本是 `User/GuidanceCommand.hpp` 里的一个类，由 `main` 里的 `static` 对象接线。
当时它和 wire contract（24 字节布局、`GMD1`、`VISION = 4`）放在一起有理由：模块不能
include `User/`，而契约要留在应用侧。后来 wire contract 整体搬进 `GuidanceLightTypes`
（access-unit 发布器要把指令并进元数据，必须能看见它），`User/` 里只剩这个 topic 到
topic 的映射——它和其他模块没有区别，却成了整张图里唯一不在 `xrobot.yaml` 里的边。

做成模块后：

* `guidance_light → shared_command` 在配置里可见，也可以单独换掉或删掉；
* `source_width` / `source_height` 这两个"检测框是什么坐标系"的常量进了 YAML，而不是
  埋在头文件默认值里；
* `main` 不再需要"必须活得比模块图长"的 static 对象。

## 约定

- `source_width` / `source_height` 是**采集帧尺寸**（`GuidanceLightObservation::rect`
  的单位），不是 VPSS 工作图尺寸；改相机模式时要一起改。
- `seq` 每条指令 +1，由小核回显，用来把视觉侧和舵机侧的同一条指令对上。
- 观测 `found == false` 时仍然发一条指令，载荷为零：下游据此知道"这一帧没看到目标"，
  而不是把上一条指令当成还有效。

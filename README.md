# libbazi

Linux x86-64 服务器上的离线排盘计算库。C++17 实现，公开接口为 [C ABI v1](include/bazi.h)。加载两个本地数据包后可以并发查询，无需网络、系统时区数据库、Python 或外部天文服务。库不监听端口，宿主服务负责接收用户请求和管理引擎实例。

## 构建及安装

源码树的 `data/` 含可直接使用的时区和天文数据，常规构建不下载任何文件。

```sh
cmake -S . -B build/release -DCMAKE_BUILD_TYPE=Release
cmake --build build/release --parallel
ctest --test-dir build/release --output-on-failure
cmake --install build/release
```

正式交付目录固定为 `build/install/`。后端链接 `build/install/lib/libbazi.so`，部署时保留 SONAME 软链接及目标文件。版本由 Git、CMake `VERSION` 及 `SOVERSION` 管理。

交付物为 `lib/libbazi.so.1` 及其目标文件、`include/bazi.h`、`share/bazi/` 中的两个数据包和 `share/licenses/bazi/`。部署到老版本 Linux 时，在目标发行版或相同 glibc/libstdc++ 基线上编译。

## 完整命盘与运势：Protobuf v1

安装目录 `share/bazi/proto/` 是跨语言生成器的导入根目录。`share/bazi/catalog/` 交付 `manifest.json` 与简繁中文词典，宿主或客户端按版本加载，动态库不读词典。示例 [examples/chart.py](examples/chart.py) 用 Python 3.11、`protobuf==7.36.2` 和 protoc 36.2 直接调用安装后的动态库：

```sh
prefix="$PWD/build/install"
assets="$prefix/share/bazi"
python3.11 -I examples/chart.py "$prefix/lib/libbazi.so" "$assets/tzdb-2026f.tzpack" \
  "$assets/astro-v1.astropack" "$assets/proto" 2024-02-10T16:00:00 --sex male
```

业务调用只需 `bazi_abi_version`、`bazi_create_v1` 或 `bazi_create_from_memory_v1`、`bazi_destroy`，下列三个计算/查询函数和两个 Buffer 函数。原有 C 结构体接口继续保留。

| C 函数 | 请求 | 响应（包名 `bazi.v1`） |
|---|---|---|
| `bazi_engine_info_v1` | 无 | [EngineInfo](proto/bazi/v1/rules.proto) |
| `bazi_compute_chart_v1` | ChartRequest | [ChartResponse](proto/bazi/v1/chart.proto) |
| `bazi_expand_luck_v1` | ExpandLuckRequest | [ExpandLuckResponse](proto/bazi/v1/luck.proto) |

- 请求为 Protobuf 原始字节，最多 64 KiB；只在调用期间借用。ABI 失败时 `*out=NULL`，损坏的字节流返回 `BAZI_INVALID_PROTOBUF`。`BAZI_OK` 返回独立的 `BaziBuffer`；用 `bazi_buffer_data(buffer, &size)` 读取，按长度解析并检查 `outcome` 的 `result` 或 `error`。错误可带 `diagnostics`，例如夏令时重复时间的两组候选。读完调用 `bazi_buffer_destroy`，不可自行 free。Buffer 可比 Engine 活得更久，不可与自身销毁并发读取。
- [ChartInput](proto/bazi/v1/time.proto) 必须给公历或农历日期、地区、精度、时和分；精确输入必须显式给秒，即使它是 0。整分钟模式取分钟起点。农历输入先转对应公历记录日，再按地区解释时间。缺失时辰由宿主处理。默认自动时区、拒绝重复时间、民用时、子正换日。太阳时必须给东正西负经度。见[边界诊断](docs/diagnostics.md)。
- [规则](proto/bazi/v1/rules.proto) 的 0 表示采用默认值，当前各项默认值均为 1。只支持规则集 1，可分别覆盖换日、藏干、长生、顺逆、折算和神煞开关。有效规则随响应回显。天文包版本由格式、天文模型和包内时标修订号组成。`confirmed_before_unix_sec` 是预测范围起点。
- [公共语义](proto/bazi/v1/common.proto) 枚举 0 留给未指定。业务协议中的甲、子、木、阳均为 1。`EntityRef.hidden_index` 是可选零基数组下标；动态实体由本次响应内的 `node_id` 定位，原局按四柱槽位定位。日主角色与十神独立。详见[基础属性和宫位](docs/traits.md)、[关系](docs/relations.md)、[神煞](docs/shensha.md)。只报告组合与命中证据，不推断吉凶或合化成败。
- 命盘含十步大运概览。未给性别且未指定方向时省略起运、大运及需要性别的神煞；仍可查询流年和流月。完整运势按原输入和规则重新计算，`first`、`last` 两端均包含，`last=0` 只查 `first`。步数从 1 开始，年份指立春年，流月从寅月 1 起，`month=0` 查全年。每次最多 120 个主节点。时间区间左闭右开，关系有效期取参与节点的交集；`context` 提供引用所需的大运和流年。详见[行运规则](docs/luck.md)。

## 基础四柱 C11 调用

将下例保存为 `build/example.c`：

```c
#include <stdio.h>
#include "bazi.h"

int main(int argc, char **argv) {
    if (argc != 3) return 2;
    BaziEngine *engine = NULL;
    BaziStatus status = bazi_create_v1(argv[1], argv[2], &engine);
    if (status != BAZI_OK) return 1;
    BaziRequestV1 req = {
        .struct_size = sizeof req,
        .region = BAZI_MAINLAND,
        .civil = {2024, 2, 4, 16, 27, 8, 0},
        .clock = BAZI_APPARENT_SOLAR,
        .has_longitude = 1,
        .longitude_deg = 116.4074
    };
    BaziChartV1 result = {.struct_size = sizeof result};
    status = bazi_compute_v1(engine, &req, &result);
    if (status == BAZI_OK) {
        printf("year=%d/%d month=%d/%d day=%d/%d hour=%d/%d\n",
               result.year.stem, result.year.branch, result.month.stem, result.month.branch,
               result.day.stem, result.day.branch, result.hour.stem, result.hour.branch);
    }
    bazi_destroy(engine);
    return status == BAZI_OK ? 0 : 1;
}
```

```sh
prefix="$PWD/build/install"
cc -std=c11 build/example.c -I"$prefix/include" -L"$prefix/lib" -Wl,-rpath,"$prefix/lib" -lbazi -o build/example
build/example "$prefix/share/bazi/tzdb-2026f.tzpack" "$prefix/share/bazi/astro-v1.astropack"
```

天干地支分别从甲、子起按 0 编号。2024 年立春对应东八区 `16:27:07.592518`（当前数据包的计算值）。例中出生瞬间在交节之后，故年、月为甲辰、丙寅，即 `0/4` 和 `2/2`。即使太阳钟面早于 16:27，年、月也保持不变。

## 时间语义

- 出生公历 1900–2100 年，日期转换可至 2220 年。大陆仅接收北京时间记录，1950 年起自动使用上海时区规则；港澳台从 1949 年起使用各自规则。更早的记录视作已折算到东八区，1949 年以前标记 `BAZI_HISTORICAL_APPROX`。`BAZI_FIXED_UTC8` 明确覆盖实际地区偏移。无新疆地方时间推断。
- `BAZI_FOLD` 仍返回两个有序候选；用 `BAZI_EARLIER` / `BAZI_LATER` 选择。`BAZI_GAP` 返回前后偏移和跳变点。错误时不要使用完整排盘结果。独立调用 `bazi_resolve_v1` 不需要经度，只解释时间记录。
- 微秒为零也保持原值。不接收 `second=60`。`BAZI_WHOLE_MINUTE` 要求秒、微秒都为零，以分钟起点计算；若这一分钟内跨节，返回 `BAZI_CROSSES_TERM`。`NEAR` 标记表示在边界前后 60 秒以内。
- 年柱从立春开始，月柱按十二节的 `[当前节, 下一节)` 判断。节气序号从小寒 0 开始，偶数为节，奇数为中气。用 `bazi_term_v1` 查询时刻，用 `bazi_moons_v1` 查询夹住给定 TT 的两次朔；TT 微秒相对 J2000.0 TT 正午。日期归属和置闰始终按固定东八区钟面，图表内农历日期由出生瞬间折算，可能与夏令时记录的公历日不同。
- 日柱和时柱按所选钟面。默认零点换日，`BAZI_ZI_START` 为 23 点换日，两者的晚子时时干均取次日。经度东正，平太阳时偏移为经度 × 240 秒，真太阳时再加均时差。现代太阳钟面以 UTC 近似 UT1，不含逐日 DUT1 修正；这项近似不参与交节比较。
- 1960 年前以历史 UT1 和 ΔT 估算，1960–1971 年采用早期 UTC 漂移段，1972 年起按 TAI−UTC 阶跃转换。当前包在 2027-01-01 UTC 起沿用末次已知原子偏移并标记 `BAZI_PREDICTED`。天文事件各有自己的时间尺度标记。微秒是存储分辨率。

## 服务端生命周期与更新

路径是 NUL 结尾的字符串，内存创建接口仅在创建期间借用输入。所有带 `struct_size` 的顶层结构清零后写入调用者分配的字节数。输出由调用者持有，不跨 ABI 传递 C++ 对象。用 `bazi_info_v1` 查询时区版本、模型和时标有效期。

服务启动时加载一个不可变实例，请求持有活动实例的引用，计算过程不需要外部锁。更新时以新包构造独立实例，回归通过再切换宿主引用，旧请求结束后销毁旧实例。不要原地修改活动文件，也不要在有读者时调用 `bazi_destroy`。参见 [并发替换示例](tests/test_instances.cpp)。

### 时区数据

固定来源和归档校验值见 [tzdb.lock.json](tools/tzdb.lock.json)。使用 [IANA](https://www.iana.org/time-zones) 同版本 tzcode 和 tzdata，私有编译的 [CCTZ 子集](vendor/cctz/UPSTREAM) 只解析内存中的规则。检查上游四地区政策、历史规则变化后按需更新，比较工具退出码 1 表示需审核差异。

```sh
python3 -I tools/test_build_tzpack.py
python3 -I tools/build_tzpack.py --tzcode build/input/tzcode/tzcode2026f.tar.gz \
  --tzdata build/input/tzdata/tzdata2026f.tar.gz --output build/candidate.tzpack
python3 -I tools/compare_tzpack.py data/tzdb-2026f.tzpack build/candidate.tzpack
```

### 天文事件和时间尺度

生成工具使用 Python 3.11 及 [固定依赖](tools/requirements.txt)。将 [NASA JPL DE440](https://ssd.jpl.nasa.gov/ftp/eph/planets/bsp/de440.bsp) 存放于单独目录。工具先核验星历 SHA-256。时标更新前核对 [IERS Bulletin C](https://hpiers.obspm.fr/iers/bul/bulc/bulletinc.dat)、ERFA 表和 `tools/build_scale.py` 中的有效期及末次偏移断言。数据包更新无需重新编译共享库。

```sh
python3.11 -m venv .venv
.venv/bin/python -I -m pip install -r tools/requirements.txt
.venv/bin/python -I tools/build_scale.py --output build/scale.bin
OPENBLAS_NUM_THREADS=1 .venv/bin/python -I tools/build_astropack.py \
  --de440 build/input/de440/de440.bsp --scale build/scale.bin --output build/candidate.astropack
```

`BAZIASTR` v1 为小端定长格式，64 字节头布局见 `tools/build_astropack.py` 的 `HEADER`。依次存储 1898–2225 年节气 TT 微秒、同范围内合朔 TT 微秒、1899-12-29 至 2101-01-03 每日 TT 正午的均时差（0.1 秒）及 `BZSCALE1` 时间尺度数据。节气、合朔使用 DE440 + ERFA 独立求根；均时差使用 DE440 + Skyfield 视赤经和视恒星时生成。无位压缩。发布前用 `-DBAZI_TZPACK=绝对路径` 和 `-DBAZI_ASTROPACK=绝对路径` 指定待测数据。

### 历表回归

[香港天文台逐年公农历对照](https://www.hko.gov.hk/tc/gts/time/conversion.htm) 仅用于可选测试。在 `build/hko/` 放置 `T1901c.txt` 至 `T2026c.txt`，配置 `-DBAZI_HKO_DIR="$PWD/build/hko"` 后运行 CTest。1949 年起的差异会使测试失败；此前采用现代东八区历法回推，1914、1916、1920 年共 90 天差异仅报告。普通构建和原生测试无需该目录。

## Protobuf 运行时与复测

业务协议选用 [upb v36.2 私有源码子集](vendor/upb/UPSTREAM)，`bazi_upb` 为隐藏符号的 PIC 静态库。正式库保持 C ABI v1，业务接口通过 upb 编解码。常规构建直接使用随源码提供的生成文件，无需安装 protoc、Abseil 或系统 Protobuf。升级时同步更新运行时、protoc、两个 upb 插件和生成代码。

协议更新后在项目根目录重新生成 upb 文件、简繁词典，并用正式协议执行跨语言测试。修改已发布协议时保留旧字段号和枚举值，删除字段后保留其编号和名称，开放 ID 永不复用。选配 `-DBAZI_PROTO_PYTHON=/绝对路径/python` 可把 Python 业务回归加入 CTest。

```sh
protoc -Iproto --upb_out=src/generated --upb_minitable_out=src/generated proto/bazi/v1/*.proto
python3 -I tools/catalog.py
python3 -I tools/catalog.py --check
cmake --build build/release --parallel
python3.11 -I tests/test_business.py build/release/libbazi.so data/tzdb-2026f.tzpack data/astro-v1.astropack proto --bench
```

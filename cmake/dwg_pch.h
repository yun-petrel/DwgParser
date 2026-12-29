// GJ-1：dwg_core 专用的 std-only 预编译头。
// 刻意不包含任何仓内业务头：各 TU 的 include 顺序保持不变，PCH 只吃掉标准库模板实例化。
#pragma once
#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <map>
#include <memory>
#include <optional>
#include <string>
#include <unordered_map>
#include <variant>
#include <vector>

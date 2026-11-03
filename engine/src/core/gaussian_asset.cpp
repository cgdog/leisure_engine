#include "leisure/core/gaussian_asset.h"

#include "utf8_path.h"
#include <algorithm>
#include <array>
#include <bit>
#include <cctype>
#include <charconv>
#include <cmath>
#include <cstring>
#include <fstream>
#include <limits>
#include <sstream>
#include <unordered_map>

namespace leisure {
namespace {
struct Property {
  std::string name;
  int size;
  bool floating;
  bool signed_value;
};
bool ScalarType(const std::string &type, Property &p) {
  if (type == "float" || type == "float32") {
    p.size = 4;
    p.floating = true;
  } else if (type == "double" || type == "float64") {
    p.size = 8;
    p.floating = true;
  } else if (type == "char" || type == "int8") {
    p.size = 1;
    p.signed_value = true;
  } else if (type == "uchar" || type == "uint8")
    p.size = 1;
  else if (type == "short" || type == "int16") {
    p.size = 2;
    p.signed_value = true;
  } else if (type == "ushort" || type == "uint16")
    p.size = 2;
  else if (type == "int" || type == "int32") {
    p.size = 4;
    p.signed_value = true;
  } else if (type == "uint" || type == "uint32")
    p.size = 4;
  else
    return false;
  return true;
}
bool ReadScalar(std::istream &in, const Property &p, bool binary,
                double &value) {
  if (!binary) {
    std::array<char, 128> token{};
    size_t length = 0;
    in >> std::ws;
    while (in.peek() != std::char_traits<char>::eof() &&
           !std::isspace(static_cast<unsigned char>(in.peek()))) {
      if (length == token.size())
        return false;
      token[length++] = static_cast<char>(in.get());
    }
    if (!length)
      return false;
    auto result = std::from_chars(token.data(), token.data() + length, value);
    return result.ec == std::errc() && result.ptr == token.data() + length;
  }
  std::array<unsigned char, 8> bytes{};
  if (!in.read(reinterpret_cast<char *>(bytes.data()), p.size))
    return false;
  uint64_t bits = 0;
  for (int i = 0; i < p.size; ++i)
    bits |= uint64_t(bytes[i]) << (8 * i);
  if (p.floating)
    value = p.size == 4 ? double(std::bit_cast<float>(uint32_t(bits)))
                        : std::bit_cast<double>(bits);
  else if (p.signed_value) {
    if (p.size == 1)
      value = static_cast<int8_t>(bits);
    if (p.size == 2)
      value = static_cast<int16_t>(bits);
    if (p.size == 4)
      value = static_cast<int32_t>(bits);
  } else
    value = double(bits);
  return true;
}
bool Finite(const Vec3 &v) {
  return std::isfinite(v.x) && std::isfinite(v.y) && std::isfinite(v.z);
}
} // namespace

std::string GaussianImportKey(const GaussianImportSettings &s) {
  std::string key;
  auto append = [&](auto value) {
    key += std::to_string(value);
    key += ':';
  };
  for (int c = 0; c < 3; ++c)
    for (int r = 0; r < 3; ++r)
      append(std::bit_cast<uint32_t>(s.source_to_engine_basis[c][r]));
  append(std::bit_cast<uint32_t>(s.unit_scale));
  for (int i = 0; i < 3; ++i)
    append(std::bit_cast<uint32_t>(s.translation[i]));
  append(s.max_gaussians);
  append(s.max_decoded_bytes);
  append(std::bit_cast<uint32_t>(s.max_scale));
  return key;
}

GaussianLoadResult LoadGaussianPly(const std::filesystem::path &path,
                                   const GaussianImportSettings &settings) {
  GaussianLoadResult result;
  auto fail = [&](const std::string &message) {
    result.data = {};
    result.error = PathToUtf8(path) + ": " + message;
    return std::move(result);
  };
  if (!std::isfinite(settings.unit_scale) || settings.unit_scale <= 0 ||
      !std::isfinite(settings.max_scale) || settings.max_scale <= 0 ||
      !Finite(settings.translation))
    return fail("invalid import scale/translation");
  const Mat3 &basis = settings.source_to_engine_basis;
  const Mat3 gram = glm::transpose(basis) * basis;
  for (int c = 0; c < 3; ++c)
    for (int r = 0; r < 3; ++r)
      if (!std::isfinite(gram[c][r]) ||
          std::abs(gram[c][r] - (c == r ? 1.0f : 0.0f)) > 1e-4f)
        return fail("source_to_engine_basis must be orthogonal");
  std::ifstream in(path, std::ios::binary);
  if (!in)
    return fail("cannot open Gaussian PLY");
  std::string line;
  size_t header_bytes = 0;
  auto read_line = [&]() {
    line.clear();
    char ch;
    while (in.get(ch)) {
      if (++header_bytes > 65536)
        return false;
      if (ch == '\n') {
        if (!line.empty() && line.back() == '\r')
          line.pop_back();
        return true;
      }
      line.push_back(ch);
    }
    return false;
  };
  if (!read_line() || line != "ply")
    return fail("missing PLY magic");
  bool binary = false, format_seen = false, vertex_seen = false, ended = false;
  uint64_t count = 0, stride = 0;
  std::vector<Property> properties;
  std::unordered_map<std::string, size_t> indices;
  while (read_line()) {
    std::istringstream row(line);
    std::string tag;
    row >> tag;
    if (tag == "comment" || tag == "obj_info" || tag.empty())
      continue;
    if (tag == "format") {
      std::string format, version;
      row >> format >> version;
      if (format_seen || version != "1.0" ||
          (format != "ascii" && format != "binary_little_endian"))
        return fail("only ASCII/binary_little_endian PLY 1.0 is supported");
      binary = format == "binary_little_endian";
      format_seen = true;
    } else if (tag == "element") {
      std::string name, token;
      row >> name >> token;
      auto parsed =
          std::from_chars(token.data(), token.data() + token.size(), count);
      if (name != "vertex" || vertex_seen || parsed.ec != std::errc() ||
          parsed.ptr != token.data() + token.size())
        return fail("only one vertex element is supported (extra elements are "
                    "rejected)");
      if (count > settings.max_gaussians)
        return fail("vertex count exceeds configured budget");
      vertex_seen = true;
    } else if (tag == "property") {
      std::string type;
      Property p{};
      row >> type >> p.name;
      if (!vertex_seen || p.name.empty() || !ScalarType(type, p))
        return fail("unsupported property/list declaration");
      if (!indices.emplace(p.name, properties.size()).second)
        return fail("duplicate property " + p.name);
      stride += p.size;
      properties.push_back(p);
    } else if (tag == "end_header") {
      ended = true;
      break;
    } else
      return fail("unsupported header directive " + tag);
  }
  if (!ended || !format_seen || !vertex_seen)
    return fail("truncated or oversized PLY header");
  std::vector<std::string> required{
      "x",     "y",     "z",     "opacity", "scale_0", "scale_1", "scale_2",
      "rot_0", "rot_1", "rot_2", "rot_3",   "f_dc_0",  "f_dc_1",  "f_dc_2"};
  uint32_t rest_count = 0;
  for (const auto &p : properties)
    if (p.name.starts_with("f_rest_"))
      ++rest_count;
  uint32_t degree = 0;
  if (rest_count == 9)
    degree = 1;
  else if (rest_count == 24)
    degree = 2;
  else if (rest_count == 45)
    degree = 3;
  else if (rest_count != 0)
    return fail("f_rest count must be 0, 9, 24 or 45 (SH0-3)");
  for (uint32_t i = 0; i < rest_count; ++i)
    required.push_back("f_rest_" + std::to_string(i));
  for (const auto &name : required) {
    auto it = indices.find(name);
    if (it == indices.end() || !properties[it->second].floating)
      return fail("missing or non-floating property " + name);
  }
  const uint32_t coefficients = (degree + 1) * (degree + 1);
  const uint32_t sh_stride = (coefficients * 3 + 3) & ~3u;
  const uint64_t point_bytes =
      sizeof(GaussianGeometry) + sh_stride * sizeof(float);
  if (count > settings.max_decoded_bytes / point_bytes)
    return fail("decoded memory exceeds configured budget");
  if (binary) {
    auto start = in.tellg();
    in.seekg(0, std::ios::end);
    auto end = in.tellg();
    in.seekg(start);
    if (end < start || count > uint64_t(end - start) / stride)
      return fail("truncated binary vertex data");
  }
  auto &data = result.data;
  data.sh_degree = degree;
  data.sh_stride = sh_stride;
  data.source_to_engine_basis = basis;
  data.geometry.resize(static_cast<size_t>(count));
  data.sh.resize(static_cast<size_t>(count) * sh_stride, 0.0f);
  std::vector<double> values(properties.size());
  // Resolve schema once, not strings/hash tables for every coefficient of every
  // point.
  std::vector<size_t> fields;
  for (const auto &name : required)
    fields.push_back(indices.at(name));
  auto value = [&](size_t field) { return values[fields[field]]; };
  for (uint64_t i = 0; i < count; ++i) {
    const std::string context = "vertex " + std::to_string(i) + " ";
    for (size_t j = 0; j < properties.size(); ++j) {
      if (!ReadScalar(in, properties[j], binary, values[j]))
        return fail(context + properties[j].name +
                    ": truncated/invalid scalar");
      if (!std::isfinite(values[j]) ||
          std::abs(values[j]) > std::numeric_limits<float>::max())
        return fail(context + properties[j].name +
                    ": non-finite/out-of-range scalar");
    }
    Vec3 center =
        settings.unit_scale * (basis * Vec3(value(0), value(1), value(2))) +
        settings.translation;
    Vec3 scale;
    for (int axis = 0; axis < 3; ++axis) {
      const double decoded = std::exp(value(4 + axis)) * settings.unit_scale;
      if (!std::isfinite(decoded) || decoded < 1e-15 ||
          decoded > settings.max_scale)
        return fail(context + "scale_" + std::to_string(axis) +
                    ": invalid decoded scale");
      scale[axis] = float(decoded);
    }
    glm::dquat q(value(7), value(8), value(9), value(10));
    double norm = glm::length(q);
    if (!std::isfinite(norm) || norm < 1e-15)
      return fail(context + "rot: zero/invalid quaternion");
    Mat3 rotation = basis * Mat3(glm::mat3_cast(q / norm));
    Mat3 scaled = rotation;
    for (int axis = 0; axis < 3; ++axis)
      scaled[axis] *= scale[axis];
    Mat3 covariance = scaled * glm::transpose(scaled);
    if (!Finite(center) || !Finite(covariance[0]) || !Finite(covariance[1]) ||
        !Finite(covariance[2]))
      return fail(context + "position/covariance overflow");
    double logit = value(3);
    double e = std::exp(-std::abs(logit));
    float opacity = float(logit >= 0 ? 1.0 / (1.0 + e) : e / (1.0 + e));
    data.geometry[i] = {Vec4(center, opacity),
                        Vec4(covariance[0][0], covariance[1][0],
                             covariance[2][0], covariance[1][1]),
                        Vec4(covariance[2][1], covariance[2][2], 0, 0)};
    Vec3 radius =
        6.0f * Vec3(std::sqrt(covariance[0][0]), std::sqrt(covariance[1][1]),
                    std::sqrt(covariance[2][2]));
    data.bounds_min =
        i ? glm::min(data.bounds_min, center - radius) : center - radius;
    data.bounds_max =
        i ? glm::max(data.bounds_max, center + radius) : center + radius;
    for (uint32_t channel = 0; channel < 3; ++channel) {
      data.sh[i * sh_stride + channel] = float(value(11 + channel));
      for (uint32_t k = 1; k < coefficients; ++k)
        data.sh[i * sh_stride + k * 3 + channel] =
            float(value(14 + channel * (coefficients - 1) + k - 1));
    }
  }
  return result;
}
} // namespace leisure

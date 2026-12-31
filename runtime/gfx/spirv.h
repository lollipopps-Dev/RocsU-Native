// Writes SPIR-V, the shader form of Vulkan. Only what our shader translator needs. Numbers from Khronos' public SPIR-V specification.
#pragma once
#include <cstdint>
#include <cstring>
#include <initializer_list>
#include <map>
#include <string>
#include <vector>

namespace rocsu::gfx::spirv {

using Id = uint32_t;
enum Op : uint16_t {
  ExtInstImport = 11, ExtInst = 12, MemoryModel = 14, EntryPoint = 15, ExecutionMode = 16, Capability = 17, TypeVoid = 19, TypeBool = 20, TypeInt = 21, TypeFloat = 22, TypeVector = 23, TypeImage = 25, TypeSampledImage = 27, TypeArray = 28,
  TypeStruct = 30, TypePointer = 32, TypeFunction = 33, Constant = 43, ConstantComposite = 44, ConstantNull = 46, Function = 54, FunctionEnd = 56, Variable = 59, Load = 61, Store = 62, AccessChain = 65, Decorate = 71, MemberDecorate = 72,
  CompositeConstruct = 80, CompositeExtract = 81, ImageSampleImplicitLod = 87, ImageSampleExplicitLod = 88, ImageSampleDrefImplicitLod = 89, ImageSampleDrefExplicitLod = 90, ImageFetch = 95,
  ImageGather = 96, ImageOf = 100, ImageQuerySizeLod = 103, ImageQueryLod = 105, ImageQueryLevels = 106, ConvertFToU = 109, ConvertFToS = 110, ConvertSToF = 111, ConvertUToF = 112, Bitcast = 124, FNegate = 127, IAdd = 128, FAdd = 129, ISub = 130, FSub = 131, IMul = 132,
  FMul = 133, FDiv = 136, UMulExtended = 151, SMulExtended = 152, IsInf = 157, LogicalOr = 166, LogicalAnd = 167, LogicalNot = 168, Select = 169, IEqual = 170, INotEqual = 171, UGreaterThan = 172, SGreaterThan = 173,
  UGreaterThanEqual = 174, SGreaterThanEqual = 175, SLessThan = 177, SLessThanEqual = 179, FOrdEqual = 180, FUnordNotEqual = 183, FOrdLessThan = 184, FOrdGreaterThan = 186, FOrdLessThanEqual = 188,
  FOrdGreaterThanEqual = 190, ShiftRightLogical = 194, ShiftRightArithmetic = 195, ShiftLeftLogical = 196, BitwiseOr = 197, BitwiseXor = 198, BitwiseAnd = 199, Not = 200, BitFieldSExtract = 202,
  BitFieldUExtract = 203, DPdx = 207, DPdy = 208, LoopMerge = 246, SelectionMerge = 247, Label = 248, Branch = 249, BranchConditional = 250, Kill = 252, Return = 253,
};
enum Glsl : uint32_t { RoundEven = 2, Trunc = 3, FAbs = 4, Floor = 8, Ceil = 9, Fract = 10, Sin = 13, Cos = 14, Exp2 = 29, Log2 = 30, Sqrt = 31, InverseSqrt = 32, UMin = 38, SMin = 39, UMax = 41, SMax = 42, FMaxNumber = 80, FMinNumber = 79, ClampNumber = 81 };
enum Storage : uint32_t { Constants = 0, Input = 1, Uniform = 2, Output = 3, Local = 7, PushConstant = 9 };
enum Decoration : uint32_t { Block = 2, ArrayStride = 6, BuiltIn = 11, NoPerspective = 13, Flat = 14, Centroid = 16, Invariant = 18, NoContraction = 42, Location = 30, Binding = 33, DescriptorSet = 34, Offset = 35 };
enum BuiltInValue : uint32_t { Position = 0, PointSize = 1, FragCoord = 15, FrontFacing = 17, FragDepth = 22, VertexIndex = 42, InstanceIndex = 43 };

class Writer {
 public:
  Id fresh() { return next_++; }
  static void put(std::vector<uint32_t>& to, Op op, std::initializer_list<uint32_t> a, const std::vector<uint32_t>& more = {}) {
    to.push_back(uint32_t(a.size() + more.size() + 1) << 16 | op);
    to.insert(to.end(), a); to.insert(to.end(), more.begin(), more.end());
  }
  void emit(Op op, std::initializer_list<uint32_t> a) { put(body_, op, a); }                                             // without a result
  Id make(Op op, Id type, std::initializer_list<uint32_t> a) { const Id r = fresh(); put(body_, op, {type, r}, a); if (exact && (op == FMul || op == FAdd || op == FSub)) decorate(r, NoContraction); return r; }  // with one
  Id makeLong(Op op, Id type, const std::vector<uint32_t>& a) { const Id r = fresh(); put(body_, op, {type, r}, a); return r; }
  Id glsl(Glsl f, Id type, std::initializer_list<uint32_t> a) { const Id r = fresh(); put(body_, ExtInst, {type, r, GLSL, f}, a); return r; }

  // Types and constants exist once each.
  Id type(Op op, std::initializer_list<uint32_t> a, bool shared = true) {
    std::vector<uint32_t> key{op}; key.insert(key.end(), a);
    if (shared) if (auto f = known_.find(key); f != known_.end()) return f->second;
    const Id r = fresh();
    put(globals_, op, {r}, a);
    if (shared) known_[key] = r;
    return r;
  }
  Id constant(Id type, uint32_t v) {
    std::vector<uint32_t> key{Constant, type, v};
    if (auto f = known_.find(key); f != known_.end()) return f->second;
    const Id r = known_[key] = fresh();
    put(globals_, Constant, {type, r, v});
    return r;
  }
  Id fixed(Id type, std::initializer_list<uint32_t> parts) {  // several constants together
    std::vector<uint32_t> key{ConstantComposite, type}; key.insert(key.end(), parts);
    if (auto f = known_.find(key); f != known_.end()) return f->second;
    const Id r = known_[key] = fresh();
    put(globals_, ConstantComposite, {type, r}, parts);
    return r;
  }
  Id pointer(Storage s, Id to) { return type(TypePointer, {s, to}); }
  Id voidType() { return type(TypeVoid, {}); }
  Id boolean() { return type(TypeBool, {}); }
  Id uint() { return type(TypeInt, {32, 0}); }
  Id sint() { return type(TypeInt, {32, 1}); }
  Id real() { return type(TypeFloat, {32}); }
  Id vector(Id of, uint32_t n) { return type(TypeVector, {of, n}); }
  Id u(uint32_t v) { return constant(uint(), v); }
  Id f(float v) { uint32_t b; memcpy(&b, &v, 4); return constant(real(), b); }

  Id global(Storage s, Id of) {  // inputs, outputs, uniform things
    const Id p = pointer(s, of), r = fresh();
    put(globals_, Variable, {p, r, s});
    if (s == Input || s == Output) interface_.push_back(r);
    return r;
  }
  Id local(Id of, uint32_t n = 1) {  // starts as zero
    const Id t = n == 1 ? of : type(TypeArray, {of, u(n)}), p = pointer(Local, t), zero = type2(ConstantNull, t), r = fresh();
    put(locals_, Variable, {p, r, Local, zero});
    return r;
  }
  void decorate(Id what, Decoration d, std::initializer_list<uint32_t> a = {}) { put(notes_, Decorate, {what, d}, a); }
  void decorateMember(Id what, uint32_t n, Decoration d, uint32_t v) { put(notes_, MemberDecorate, {what, n, d, v}); }
  Id load(Id type, Id from) { return make(Load, type, {from}); }
  void store(Id to, Id v) { emit(Store, {to, v}); }
  void label(Id l) { emit(Label, {l}); }

  // `if`: open returns what close needs.
  Id open(Id condition) {
    const Id yes = fresh(), after = fresh();
    emit(SelectionMerge, {after, 0}); emit(BranchConditional, {condition, yes, after}); label(yes);
    return after;
  }
  void close(Id after) { emit(Branch, {after}); label(after); }

  bool exact = false;       // every multiplication and addition is rounded, as on the console. A chip likes to make one step of both, in one shader but not in the next
  bool asksImages = false;  // needs a capability of its own

  std::vector<uint32_t> finish(bool pixel, bool writesDepth) {
    std::vector<uint32_t> o{0x07230203, 0x00010300, 0, 0, 0};
    const Id nothing = voidType(), main = fresh(), kind = type(TypeFunction, {nothing}), start = fresh();
    o[3] = next_;
    put(o, Capability, {1});  // Shader
    if (asksImages) put(o, Capability, {50});  // ImageQuery
    put(o, ExtInstImport, {GLSL}, text("GLSL.std.450"));
    put(o, MemoryModel, {0, 1});
    std::vector<uint32_t> tail = text("main"); tail.insert(tail.end(), interface_.begin(), interface_.end());
    put(o, EntryPoint, {pixel ? 4u : 0u, main}, tail);
    if (pixel) put(o, ExecutionMode, {main, 7});  // the first line is at the top
    if (writesDepth) put(o, ExecutionMode, {main, 12});
    for (const auto* part : {&notes_, &globals_}) o.insert(o.end(), part->begin(), part->end());
    put(o, Function, {nothing, main, 0, kind}); put(o, Label, {start});
    for (const auto* part : {&locals_, &body_}) o.insert(o.end(), part->begin(), part->end());
    put(o, Return, {}); put(o, FunctionEnd, {});
    return o;
  }

 private:
  static constexpr Id GLSL = 1;
  static std::vector<uint32_t> text(const std::string& s) { std::vector<uint32_t> w(s.size() / 4 + 1); memcpy(w.data(), s.data(), s.size()); return w; }
  Id type2(Op op, Id t) {
    std::vector<uint32_t> key{op, t};
    if (auto f = known_.find(key); f != known_.end()) return f->second;
    const Id r = known_[key] = fresh();
    put(globals_, op, {t, r});
    return r;
  }
  Id next_ = 2;
  std::vector<uint32_t> notes_, globals_, locals_, body_, interface_;
  std::map<std::vector<uint32_t>, Id> known_;
};

}  // namespace rocsu::gfx::spirv

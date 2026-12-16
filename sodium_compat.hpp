#pragma once
namespace renodx::utils::vtable {
inline std::atomic_uint64_t transaction_contended{};
inline std::mutex& TransactionMutex() {
  static std::mutex transaction;
  return transaction;
}
inline bool BeginTransaction() {
  LONG result = DetourTransactionBegin();
  if (result == ERROR_INVALID_OPERATION) ++transaction_contended;
  return result == NO_ERROR;
}
}
namespace renodx::utils::directx {
// Borrowed identity token. The caller holds the original COM reference.
inline IUnknown* NativeIdentity(IUnknown* object) {
  IUnknown* identity = nullptr;
  if (!object) return nullptr;
  ReShadeRetrieveBaseInterface* base = nullptr;
  if (SUCCEEDED(object->QueryInterface(IID_PPV_ARGS(&base))) && base) {
    object = base;
    base->Release();
  }
  if (FAILED(object->QueryInterface(IID_PPV_ARGS(&identity)))) return nullptr;
  identity->Release();
  return identity;
}
inline bool SameNativeObject(IUnknown* a, IUnknown* b) {
  auto id = NativeIdentity(a);
  return id && id == NativeIdentity(b);
}
}

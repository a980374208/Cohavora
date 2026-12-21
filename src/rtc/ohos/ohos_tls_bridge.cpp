// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

#include "ohos_tls_bridge.h"

#include "ohos_log.h"
#include "kernel/kernel_runtime.h"

#include <info/application_target_sdk_version.h>
#include <network/netstack/net_ssl/net_ssl_c.h>

#include <openssl/bio.h>
#include <openssl/err.h>
#include <openssl/pem.h>
#include <openssl/ssl.h>
#include <openssl/x509.h>
#include <openssl/x509v3.h>

#include <dirent.h>
#include <sys/stat.h>

#include <algorithm>
#include <cstdint>
#include <cstring>
#include <fstream>
#include <memory>
#include <mutex>
#include <string>
#include <utility>
#include <vector>

#include <atomic>

namespace livekit::ohos {
namespace {

using BioPtr = std::unique_ptr<BIO, decltype(&BIO_free)>;
using X509Ptr = std::unique_ptr<X509, decltype(&X509_free)>;
using X509StorePtr = std::unique_ptr<X509_STORE, decltype(&X509_STORE_free)>;

constexpr const char* kSystemCaFiles[] = {
    "/etc/ssl/certs/cacert.pem",
    "/etc/ssl/certs/ca-certificates.crt",
};

constexpr const char* kSystemCaDirs[] = {
    "/system/etc/security/certificates",
    "/etc/ssl/certs",
};

constexpr const char* kUserCaDirs[] = {
    "/data/certificates/user_cacerts/0",
    "/data/certificates/user_cacerts",
};

std::atomic<bool> g_trust_user_ca{false};

std::mutex& VerifierMutex() {
    static auto* const m = new std::mutex();
    return *m;
}

OhosHostCertVerifierFn& StoredVerifier() {
    static auto* const fn = new OhosHostCertVerifierFn();
    return *fn;
}

bool FileExists(const char* path) {
    struct stat st{};
    return path && stat(path, &st) == 0 && S_ISREG(st.st_mode);
}

bool DirExists(const char* path) {
    struct stat st{};
    return path && stat(path, &st) == 0 && S_ISDIR(st.st_mode);
}

void AppendPemFromX509(X509* cert, std::string& out_pem, std::size_t max_bytes) {
    if (!cert) return;
    BioPtr bio(BIO_new(BIO_s_mem()), &BIO_free);
    if (!bio || PEM_write_bio_X509(bio.get(), cert) != 1) {
        return;
    }
    char* data = nullptr;
    const long len = BIO_get_mem_data(bio.get(), &data);
    if (len <= 0 || !data) return;
    if (max_bytes == 0 || out_pem.size() + static_cast<std::size_t>(len) <= max_bytes) {
        out_pem.append(data, static_cast<std::size_t>(len));
    }
}

void ReadCertFileIntoStoreAndPem(
    const std::string& file_path,
    X509_STORE* store,
    std::string* out_pem,
    std::size_t max_bytes,
    std::size_t& loaded_count) {
    std::ifstream in(file_path, std::ios::binary | std::ios::ate);
    if (!in.is_open()) return;
    const auto sz = in.tellg();
    if (sz <= 0 || sz > 8 * 1024 * 1024) return;
    std::string raw(static_cast<std::size_t>(sz), '\0');
    in.seekg(0, std::ios::beg);
    if (!in.read(raw.data(), sz)) return;

    // Try PEM first (single or multi-cert bundle).
    bool parsed_pem = false;
    {
        BioPtr bio(BIO_new_mem_buf(raw.data(), static_cast<int>(raw.size())), &BIO_free);
        if (bio) {
            while (true) {
                X509Ptr cert(PEM_read_bio_X509(bio.get(), nullptr, nullptr, nullptr), &X509_free);
                if (!cert) break;
                parsed_pem = true;
                if (store) {
                    if (X509_STORE_add_cert(store, cert.get()) == 1) {
                        ++loaded_count;
                    } else {
                        ERR_clear_error();
                    }
                }
                if (out_pem) {
                    AppendPemFromX509(cert.get(), *out_pem, max_bytes);
                }
            }
            ERR_clear_error();
        }
    }
    if (!parsed_pem) {
        // Fallback: DER-encoded individual certificate file (common on Android/OHOS *.0).
        const unsigned char* p = reinterpret_cast<const unsigned char*>(raw.data());
        X509Ptr cert(d2i_X509(nullptr, &p, static_cast<long>(raw.size())), &X509_free);
        if (cert) {
            if (store) {
                if (X509_STORE_add_cert(store, cert.get()) == 1) {
                    ++loaded_count;
                } else {
                    ERR_clear_error();
                }
            }
            if (out_pem) {
                AppendPemFromX509(cert.get(), *out_pem, max_bytes);
            }
        }
        ERR_clear_error();
    }
}

void ScanDirectoryCertificates(
    const char* dir_path,
    X509_STORE* store,
    std::string* out_pem,
    std::size_t max_bytes,
    std::size_t& loaded_count) {
    if (!DirExists(dir_path)) return;
    DIR* dir = opendir(dir_path);
    if (!dir) return;
    while (struct dirent* entry = readdir(dir)) {
        if (entry->d_name[0] == '\0' || entry->d_name[0] == '.') continue;
        std::string full = std::string(dir_path) + "/" + entry->d_name;
        if (!FileExists(full.c_str())) continue;
        ReadCertFileIntoStoreAndPem(full, store, out_pem, max_bytes, loaded_count);
        if (out_pem && max_bytes > 0 && out_pem->size() >= max_bytes) {
            break;
        }
    }
    closedir(dir);
}

bool VerifyHostnameMatch(X509* leaf, const std::string& host) {
    if (!leaf || host.empty()) {
        return false;
    }
    const int ip_rc = X509_check_ip_asc(leaf, host.c_str(), 0);
    if (ip_rc == 1) {
        return true;
    }
    if (ip_rc == 0) {
        return false;
    }
    return X509_check_host(leaf, host.data(), host.size(), 0, nullptr) == 1;
}

bool VerifyWithOhosNetStack(const std::string& host,
                            const std::vector<std::vector<uint8_t>>& chain_ders) {
    if (chain_ders.empty()) {
        return false;
    }

    std::vector<NetStack_CertBlob> blobs;
    blobs.reserve(chain_ders.size());
    for (const auto& der : chain_ders) {
        if (der.empty()) continue;
        NetStack_CertBlob blob{};
        blob.type = NETSTACK_CERT_TYPE_DER;
        blob.size = static_cast<uint32_t>(der.size());
        blob.data = const_cast<uint8_t*>(der.data());
        blobs.push_back(blob);
    }
    if (blobs.empty()) {
        return false;
    }

    if (APIAVAILABLE(26, 0, 0)) {
        NetStack_CertBlob* sorted_chain = nullptr;
        size_t sorted_count = 0;
        const char* expected_host = host.empty() ? "" : host.c_str();
        const uint32_t rc = OH_NetStack_CreateAndVerifySortedCertChain(
            blobs.data(), blobs.size(), nullptr, expected_host, &sorted_chain, &sorted_count);
        if (sorted_chain) {
            OH_NetStack_FreeCertChain(sorted_chain, sorted_count);
        }
        if (rc == 0) {
            return true;
        }
    }

    if (OH_NetStack_CertVerification(&blobs[0], nullptr) == 0) {
        return true;
    }

    if (!host.empty()) {
        NetStack_Certificates host_certs{};
        const int32_t fetch_rc =
            OH_NetStack_GetCertificatesForHostName(host.c_str(), &host_certs);
        bool matched = false;
        if (fetch_rc == 0 && host_certs.content != nullptr && host_certs.length > 0) {
            for (size_t i = 0; i < host_certs.length; ++i) {
                const char* pem = host_certs.content[i];
                if (!pem || *pem == '\0') continue;
                NetStack_CertBlob ca_blob{};
                ca_blob.type = NETSTACK_CERT_TYPE_PEM;
                ca_blob.size = static_cast<uint32_t>(std::strlen(pem));
                ca_blob.data = const_cast<uint8_t*>(reinterpret_cast<const uint8_t*>(pem));
                if (OH_NetStack_CertVerification(&blobs[0], &ca_blob) == 0) {
                    matched = true;
                    break;
                }
            }
        }
        if (host_certs.content != nullptr) {
            OH_Netstack_DestroyCertificatesContent(&host_certs);
        }
        if (matched) {
            return true;
        }
    }

    return false;
}

int HostCertVerifyCallback(X509_STORE_CTX* store_ctx, void* /*arg*/) {
    if (!store_ctx) return 0;
    const int base_ok = X509_verify_cert(store_ctx);
    const int err = X509_STORE_CTX_get_error(store_ctx);

    std::string host;
    if (X509_VERIFY_PARAM* param = X509_STORE_CTX_get0_param(store_ctx)) {
        if (const char* h = X509_VERIFY_PARAM_get0_host(param, 0)) {
            if (*h != '\0') host = h;
        }
        if (host.empty()) {
            if (char* ip = X509_VERIFY_PARAM_get1_ip_asc(param)) {
                host = ip;
                OPENSSL_free(ip);
            }
        }
    }

    X509* leaf = X509_STORE_CTX_get0_cert(store_ctx);
    const bool host_match_ok = host.empty() || VerifyHostnameMatch(leaf, host);
    auto verifier = GetOhosHostCertVerifier();

    if (base_ok == 1 && host_match_ok && !verifier) {
        return 1;
    }

    std::vector<std::vector<uint8_t>> chain_ders;
    STACK_OF(X509)* chain = X509_STORE_CTX_get0_untrusted(store_ctx);
    if (!chain) {
        chain = X509_STORE_CTX_get0_chain(store_ctx);
    }
    if (leaf) {
        int len = i2d_X509(leaf, nullptr);
        if (len > 0 && len <= 65536) {
            std::vector<uint8_t> der(static_cast<std::size_t>(len));
            unsigned char* out = der.data();
            if (i2d_X509(leaf, &out) == len) {
                chain_ders.push_back(std::move(der));
            }
        }
    }
    if (chain) {
        const int count = sk_X509_num(chain);
        for (int i = 0; i < count && chain_ders.size() < 16; ++i) {
            X509* cert = sk_X509_value(chain, i);
            if (!cert) continue;
            int len = i2d_X509(cert, nullptr);
            if (len > 0 && len <= 65536) {
                std::vector<uint8_t> der(static_cast<std::size_t>(len));
                unsigned char* out = der.data();
                if (i2d_X509(cert, &out) == len) {
                    chain_ders.push_back(std::move(der));
                }
            }
        }
    }
    // Avoid sending empty duplicates if leaf was already included at chain[0]
    if (chain_ders.size() >= 2 && chain_ders[0] == chain_ders[1]) {
        chain_ders.erase(chain_ders.begin());
    }

    int effective_ok = (base_ok == 1 && host_match_ok) ? 1 : 0;
    if (effective_ok == 0 && host_match_ok && GetOhosTrustUserCa()) {
        if (VerifyWithOhosNetStack(host, chain_ders)) {
            effective_ok = 1;
        }
    }

    if (verifier) {
        return verifier(host.c_str(), chain_ders, effective_ok, err) ? 1 : 0;
    }
    return effective_ok;
}

} // namespace

void SetOhosHostCertVerifier(OhosHostCertVerifierFn verifier) {
    std::lock_guard<std::mutex> lock(VerifierMutex());
    StoredVerifier() = std::move(verifier);
}

OhosHostCertVerifierFn GetOhosHostCertVerifier() {
    std::lock_guard<std::mutex> lock(VerifierMutex());
    return StoredVerifier();
}

bool LoadOhosSystemCertificates(asio::ssl::context& ssl_ctx) {
    SSL_CTX* native = ssl_ctx.native_handle();
    if (!native) return false;

    X509StorePtr store(X509_STORE_new(), &X509_STORE_free);
    if (!store) return false;

    std::size_t loaded_count = 0;
    for (const char* ca_file : kSystemCaFiles) {
        if (FileExists(ca_file)) {
            if (X509_STORE_load_file(store.get(), ca_file) == 1) {
                ++loaded_count;
            } else {
                ERR_clear_error();
                ReadCertFileIntoStoreAndPem(ca_file, store.get(), nullptr, 0, loaded_count);
            }
        }
    }
    auto loadCaDir = [&](const char* ca_dir) {
        if (!DirExists(ca_dir)) return;
        if (X509_STORE_load_path(store.get(), ca_dir) == 1) {
            ++loaded_count;
        } else {
            ERR_clear_error();
        }
        ScanDirectoryCertificates(ca_dir, store.get(), nullptr, 0, loaded_count);
    };
    for (const char* ca_dir : kSystemCaDirs) {
        loadCaDir(ca_dir);
    }
    if (GetOhosTrustUserCa()) {
        for (const char* ca_dir : kUserCaDirs) {
            loadCaDir(ca_dir);
        }
    }

    if (loaded_count == 0) {
        // Fallback to OpenSSL compiled-in defaults so environments with custom
        // SSL_CERT_FILE/SSL_CERT_DIR still function.
        X509_STORE_set_default_paths(store.get());
        ERR_clear_error();
    }

    SSL_CTX_set_cert_store(native, store.release());
    SSL_CTX_set_cert_verify_callback(native, &HostCertVerifyCallback, nullptr);
    ERR_clear_error();
    COHAVORA_OHOS_LOGI("OHOS TLS store initialized (sources/certs=%{public}zu)", loaded_count);
    return true;
}

std::string CollectOhosSystemCaPemBundle(std::size_t max_bytes) {
    std::string pem;
    std::size_t count = 0;
    for (const char* ca_file : kSystemCaFiles) {
        if (FileExists(ca_file)) {
            ReadCertFileIntoStoreAndPem(ca_file, nullptr, &pem, max_bytes, count);
            if (max_bytes > 0 && pem.size() >= max_bytes) break;
        }
    }
    auto scanDirs = [&](const char* const* dirs, std::size_t dir_count) {
        for (std::size_t i = 0; i < dir_count; ++i) {
            const char* ca_dir = dirs[i];
            if (DirExists(ca_dir)) {
                ScanDirectoryCertificates(ca_dir, nullptr, &pem, max_bytes, count);
                if (max_bytes > 0 && pem.size() >= max_bytes) break;
            }
        }
    };
    if (max_bytes == 0 || pem.size() < max_bytes) {
        scanDirs(kSystemCaDirs, sizeof(kSystemCaDirs) / sizeof(kSystemCaDirs[0]));
    }
    if (GetOhosTrustUserCa() && (max_bytes == 0 || pem.size() < max_bytes)) {
        scanDirs(kUserCaDirs, sizeof(kUserCaDirs) / sizeof(kUserCaDirs[0]));
    }
    return pem;
}

void SetOhosTrustUserCa(bool trusted) {
    g_trust_user_ca.store(trusted, std::memory_order_release);
}

bool GetOhosTrustUserCa() {
    return g_trust_user_ca.load(std::memory_order_acquire);
}

void RegisterOhosTlsTrustBridge() {
    livekit::SetTlsTrustPolicy([](asio::ssl::context& ssl_ctx) -> bool {
        return LoadOhosSystemCertificates(ssl_ctx);
    });
}

} // namespace livekit::ohos

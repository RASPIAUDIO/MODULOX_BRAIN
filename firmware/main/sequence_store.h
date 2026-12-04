#pragma once
#include "sequencers.h"
#include "waves.h"
#include <cstdio>
#include <cstring>
#include <cstdlib>
#include <memory>
#include <mutex>
#include <sys/stat.h>
#include "mbedtls/sha256.h"
#ifdef ESP_PLATFORM
#include "esp_heap_caps.h"
#endif

struct SequenceData {
    std::unique_ptr<uint8_t[],decltype(&std::free)> bytes{nullptr,std::free};
    unsigned size=0;
    std::span<const uint8_t> view() const { return {bytes.get(),size}; }
};

// Separate namespace in the sample partition: never appears as a playable WAV.
class SequenceStore {
public:
    unsigned size(const char* key) const {
        const std::lock_guard guard(mutex_); char path[48]; if(!path_for(key,path))return 0;
        struct stat s{}; return stat(path,&s)==0 && s.st_size>=16 && s.st_size<=max_sequence_bytes ? unsigned(s.st_size):0;
    }
    int read(const char* key,unsigned offset,std::span<char> output) const {
        const std::lock_guard guard(mutex_); char path[48]; if(!path_for(key,path))return -1;
        auto* f=std::fopen(path,"rb"); if(!f)return -1;
        const bool seek=std::fseek(f,offset,SEEK_SET)==0;
        const auto n=seek?std::fread(output.data(),1,output.size(),f):0;
        const bool ok=seek&&!std::ferror(f); std::fclose(f); return ok?int(n):-1;
    }
    bool load(const char* key,SequenceData& data) const {
        const std::lock_guard guard(mutex_); const auto n=size(key); if(!n)return false;
#ifdef ESP_PLATFORM
        auto* p=static_cast<uint8_t*>(heap_caps_malloc(n,MALLOC_CAP_SPIRAM|MALLOC_CAP_8BIT));
#else
        auto* p=static_cast<uint8_t*>(std::malloc(n));
#endif
        SequenceData next; next.bytes.reset(p); next.size=n;
        if(!p||read(key,0,{reinterpret_cast<char*>(p),n})!=int(n)||!valid_sequence(next.view()))return false;
        unsigned char digest[32];mbedtls_sha256_context context;
        mbedtls_sha256_init(&context);mbedtls_sha256_starts(&context,0);mbedtls_sha256_update(&context,p,n);
        mbedtls_sha256_finish(&context,digest);mbedtls_sha256_free(&context);
        char hash[15]{};for(unsigned i=0;i<7;++i)std::snprintf(hash+i*2,3,"%02x",digest[i]);
        if(std::strcmp(key,hash))return false;
        data=std::move(next); return true;
    }
    bool begin(const char* key,unsigned bytes) {
        const std::lock_guard guard(mutex_); abort();
        if(!valid_wave_key(key)||bytes<16||bytes>max_sequence_bytes)return false;
        file_=std::fopen(temporary,"wb"); if(!file_)return false;
        std::strcpy(key_.data(),key); remaining_=bytes;
        mbedtls_sha256_init(&digest_);
        if (mbedtls_sha256_starts(&digest_, 0) == 0) return true;
        abort();
        return false;
    }
    bool append(std::span<const char> bytes) {
        const std::lock_guard guard(mutex_);
        if(!file_||bytes.size()>remaining_||std::fwrite(bytes.data(),1,bytes.size(),file_)!=bytes.size())return false;
        mbedtls_sha256_update(&digest_,reinterpret_cast<const unsigned char*>(bytes.data()),bytes.size()); remaining_-=bytes.size(); return true;
    }
    bool commit() {
        const std::lock_guard guard(mutex_); if(!file_||remaining_)return false;
        unsigned char digest[32]{};
        const bool hashed = mbedtls_sha256_finish(&digest_, digest) == 0;
        mbedtls_sha256_free(&digest_);
        const bool closed=std::fclose(file_)==0; file_=nullptr;
        char hash[15]{}; for(unsigned i=0;i<7;++i)std::snprintf(hash+i*2,3,"%02x",digest[i]);
        if (!hashed || !closed || std::strcmp(hash, key_.data())) {
            std::remove(temporary);
            return false;
        }
        char path[48]; path_for(key_.data(),path);
        // Content-addressed files are immutable; never replace another sequence.
        if(size(key_.data())){std::remove(temporary);return true;}
        if (std::rename(temporary, path) != 0) {
            std::remove(temporary);
            return false;
        }
        SequenceData checked;
        if(!load(key_.data(),checked)){std::remove(path);return false;} return true;
    }
    void abort() {
        const std::lock_guard guard(mutex_);
        if (!file_) return;
        std::fclose(file_);
        file_ = nullptr;
        mbedtls_sha256_free(&digest_);
        remaining_ = 0;
        std::remove(temporary);
    }
    bool writing() const {const std::lock_guard guard(mutex_);return file_;}
private:
    static constexpr char temporary[] = "/samples/.sequence-upload";

    static bool path_for(const char* key,char(&path)[48]) {
        if(!valid_wave_key(key))return false;
        std::snprintf(path,sizeof(path),"/samples/sq_%s",key);return true;
    }
    mutable std::recursive_mutex mutex_; FILE* file_=nullptr; unsigned remaining_=0; WaveKey key_{};
    mbedtls_sha256_context digest_{};
};
inline SequenceStore& sequence_store(){static SequenceStore store;return store;}

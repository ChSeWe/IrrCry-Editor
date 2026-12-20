#include "streaming/AsyncIoRing.h"
#include <algorithm>
#include <fstream>
#include <iterator>

namespace irrcry::streaming {
AsyncIoRing::AsyncIoRing(std::size_t capacity) : capacity_(std::max<std::size_t>(capacity, 1)), worker_([this]{run();}) {}
AsyncIoRing::~AsyncIoRing(){shutdown();}
bool AsyncIoRing::request(std::filesystem::path file, IoCallback cb) {
    if (!cb || file.empty()) return false;
    { std::lock_guard lock(mutex_); if(stopping_ || requests_.size()+completions_.size()>=capacity_) return false; requests_.push_back({std::move(file),std::move(cb),{}}); }
    wake_.notify_one(); return true;
}
bool AsyncIoRing::requestEAsset(std::filesystem::path file, IoCallback cb) {
    if (!cb || file.empty()) return false;
    auto operation = [](IoResult& result, std::string& error) {
        std::ifstream f(result.path, std::ios::binary);
        if (!f) { error = "cannot open EAsset file"; return false; }
        f.seekg(0, std::ios::end);
        const auto n = f.tellg();
        if (n < 0) { error = "cannot determine EAsset size"; return false; }
        if (static_cast<unsigned long long>(n) > 2ull * 1024ull * 1024ull * 1024ull) {
            error = "EAsset exceeds 2 GiB safety limit"; return false;
        }
        result.bytes.resize(static_cast<std::size_t>(n));
        f.seekg(0);
        if (!result.bytes.empty()) f.read(reinterpret_cast<char*>(result.bytes.data()), static_cast<std::streamsize>(result.bytes.size()));
        if (!f) { error = "short read while loading EAsset"; return false; }
        assetfmt::Asset asset;
        if (!assetfmt::readEAssetBytes(result.bytes, asset, &error)) return false;
        result.decodedAsset = std::move(asset);
        return true;
    };
    {
        std::lock_guard lock(mutex_);
        if (stopping_ || requests_.size() + completions_.size() >= capacity_) return false;
        requests_.push_back({std::move(file), std::move(cb), std::move(operation)});
    }
    wake_.notify_one();
    return true;
}

bool AsyncIoRing::requestEpak(const assetfmt::Epak& archive, const assetfmt::EpakEntry& entry, IoCallback cb) {
    if (!cb || archive.file.empty()) return false;
    const auto file = archive.file;
    const auto copy = entry;
    assetfmt::Epak reader; reader.file = file;
    auto operation = [reader, copy](IoResult& result, std::string& error) mutable {
        return reader.read(copy, result.bytes, &error);
    };
    { std::lock_guard lock(mutex_); if (stopping_ || requests_.size()+completions_.size()>=capacity_) return false; requests_.push_back({file,std::move(cb),std::move(operation)}); }
    wake_.notify_one(); return true;
}

bool AsyncIoRing::requestEpakAsset(const assetfmt::Epak& archive, const assetfmt::EpakEntry& entry, IoCallback cb) {
    if (!cb || archive.file.empty()) return false;
    const auto file = archive.file;
    const auto copy = entry;
    assetfmt::Epak reader; reader.file = file;
    auto operation = [reader, copy](IoResult& result, std::string& error) mutable {
        if (!reader.read(copy, result.bytes, &error)) return false;
        assetfmt::Asset asset;
        if (!assetfmt::readEAssetBytes(result.bytes, asset, &error)) return false;
        result.decodedAsset = std::move(asset);
        return true;
    };
    { std::lock_guard lock(mutex_); if (stopping_ || requests_.size()+completions_.size()>=capacity_) return false; requests_.push_back({file,std::move(cb),std::move(operation)}); }
    wake_.notify_one(); return true;
}
void AsyncIoRing::run() noexcept {
    for(;;){
        Request req;
        { std::unique_lock lock(mutex_); wake_.wait(lock,[&]{return stopping_||!requests_.empty();}); if(stopping_&&requests_.empty())break; req=std::move(requests_.front());requests_.pop_front(); }
        Completion done;done.callback=std::move(req.callback);done.result.path=req.file;
        try {
            if (req.customRead) {
                if (!req.customRead(done.result, done.result.error) && done.result.error.empty()) done.result.error = "EPAK read failed";
            } else {
                std::ifstream f(req.file,std::ios::binary);
                if(!f) done.result.error="cannot open asset file";
                else { f.seekg(0,std::ios::end); const auto n=f.tellg();
                    if(n<0) done.result.error="cannot determine asset file size";
                    else if(static_cast<unsigned long long>(n)>2ull*1024ull*1024ull*1024ull) done.result.error="asset exceeds 2 GiB safety limit";
                    else { done.result.bytes.resize(static_cast<std::size_t>(n)); f.seekg(0);
                        if(!done.result.bytes.empty()) f.read(reinterpret_cast<char*>(done.result.bytes.data()),static_cast<std::streamsize>(done.result.bytes.size()));
                        if(!f) done.result.error="short read while loading asset";
                    }
                }
            }
        } catch(const std::exception&e){done.result.error=e.what();}
        { std::unique_lock lock(mutex_); space_.wait(lock,[&]{return stopping_||completions_.size()<capacity_;}); completions_.push_back(std::move(done)); }
    }
}
std::size_t AsyncIoRing::pollCompleted(std::size_t maximum){std::size_t count=0;while(count<maximum){Completion item;{std::lock_guard lock(mutex_);if(completions_.empty())break;item=std::move(completions_.front());completions_.pop_front();}space_.notify_one();try{item.callback(std::move(item.result));}catch(...){/* user callback failures must not kill the I/O service */}++count;}return count;}
void AsyncIoRing::shutdown() noexcept{{std::lock_guard lock(mutex_);if(stopping_)return;stopping_=true;}wake_.notify_all();space_.notify_all();if(worker_.joinable())worker_.join();}
std::size_t AsyncIoRing::pending() const noexcept{std::lock_guard lock(mutex_);return requests_.size()+completions_.size();}
void UploadBudget::enqueue(std::size_t bytes,std::function<void()> upload){if(upload)queue_.push_back({bytes,std::move(upload)});}
UploadBudgetStats UploadBudget::processFrame(){UploadBudgetStats s;const auto start=std::chrono::steady_clock::now();while(!queue_.empty()){
    const auto elapsed=std::chrono::duration<double,std::milli>(std::chrono::steady_clock::now()-start).count();
    if (queue_.front().bytes > config_.maxBytesPerFrame - std::min(config_.maxBytesPerFrame, s.uploadedBytes) ||
        (s.uploads > 0 && elapsed >= config_.maxMillisecondsPerFrame)) { s.deferred = true; break; }
    auto task=std::move(queue_.front());queue_.pop_front();task.upload();s.uploadedBytes+=task.bytes;++s.uploads;
    if(s.uploadedBytes>=config_.maxBytesPerFrame){if(!queue_.empty())s.deferred=true;break;}
}
s.elapsedMilliseconds=std::chrono::duration<double,std::milli>(std::chrono::steady_clock::now()-start).count();if(!queue_.empty())s.deferred=true;return s;}
} // namespace irrcry::streaming

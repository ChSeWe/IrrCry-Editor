#include "streaming/WorldStreaming.h"
#include "streaming/PhysicsStreaming.h"
#include "runtime/AITickScheduler.h"
#include "graphics/sort/RenderSort.h"
#include "graphics/foliage/Foliage.h"
#include "jobs/JobSystem.h"
#include <algorithm>
#include <atomic>
#include <chrono>
#include <cstdint>
#include <iostream>
#include <numeric>
#include <vector>
using Clock=std::chrono::steady_clock;
static double ms(Clock::time_point a,Clock::time_point b){return std::chrono::duration<double,std::milli>(b-a).count();}
int main(){using namespace irrcry;
    streaming::WorldStreamingConfig cfg;cfg.cellSize=128;cfg.loadRadius=768;cfg.unloadRadius=896;cfg.evaluationsPerFrame=128;streaming::WorldStreamer world(cfg);
    for(int z=0;z<10;++z)for(int x=0;x<10;++x){streaming::WorldCell c;c.coord={x,z};c.center={float(x*128),0,float(z*128)};c.lods={{0,"lod0",1<<20,true},{1,"lod1",1<<18,false},{2,"lod2",1<<16,false},{3,"lod3",1<<14,false}};c.hlodProxy="hlod";world.addCell(std::move(c));}
    std::vector<double> samples;samples.reserve(600);for(std::uint64_t f=0;f<600;++f){const streaming::Vec3 p{float((f%100)*16),0,float(((f*7)%100)*16)};auto begin=Clock::now();(void)world.update(p,f);samples.push_back(ms(begin,Clock::now()));}std::sort(samples.begin(),samples.end());auto pct=[&](double p){return samples[static_cast<std::size_t>(p*double(samples.size()-1))];};std::cout<<"OW-STREAM-TEST cells=100 updates=600 mean_ms="<<std::accumulate(samples.begin(),samples.end(),0.0)/samples.size()<<" p99_ms="<<pct(.99)<<"\n";
    graphics::foliage::FoliageLodPolicy foliagePolicy;foliagePolicy.cellSize=12.0f;graphics::foliage::FoliageManager foliage(foliagePolicy);for(int z=0;z<100;++z)for(int x=0;x<100;++x)foliage.upsert({{x,z},{float(x*12),0,float(z*12)},"vegetation_atlas",500,250,std::uint64_t(z*100+x)});auto t0=Clock::now();std::size_t batches=0;for(int f=0;f<120;++f)batches+=foliage.buildBatches({float(f*10),0,float(f*7)}).size();std::cout<<"OW-VEGETATION-TEST cells=10000 batch_visits="<<batches<<" elapsed_ms="<<ms(t0,Clock::now())<<"\n";
    std::vector<graphics::DrawItem> draws;draws.reserve(50000);for(std::uint32_t i=0;i<50000;++i){graphics::RenderItemKey k;k.shaderId=static_cast<std::uint16_t>(i%64);k.materialInstanceId=static_cast<std::uint16_t>(i%512);k.textureAtlasId=static_cast<std::uint16_t>(i%32);k.normalizedDepth=float(i%1000)/999.0f;draws.push_back({graphics::makeRenderSortKey(k),i,36});}t0=Clock::now();for(int f=0;f<60;++f)graphics::sortDrawItems(draws);const auto sortMs=ms(t0,Clock::now());t0=Clock::now();const auto drawBatches=graphics::buildDrawBatches(draws);const auto batchMs=ms(t0,Clock::now());std::cout<<"OW-CITY-HLOD-TEST sorted_draw_items=50000 iterations=60 sort_ms="<<sortMs<<" batches="<<drawBatches.size()<<" batch_plan_ms="<<batchMs<<"\n";
    runtime::AITickScheduler ai;for(std::uint64_t i=0;i<200;++i)ai.upsert(i,{float((i%20)*20),0,float((i/20)*35)});t0=Clock::now();std::size_t ticks=0;for(std::uint64_t f=0;f<600;++f)ticks+=ai.collectDue({0,0,0},f).size();std::cout<<"OW-AI-TICK-TEST agents=200 frames=600 agent_ticks="<<ticks<<" elapsed_ms="<<ms(t0,Clock::now())<<"\n";
    jobs::JobSystem jobs;std::uint64_t sum=0;std::atomic<std::uint64_t> shared{0};t0=Clock::now();jobs.parallelFor(1'000'000,4096,[&](std::size_t b,std::size_t e){std::uint64_t local=0;for(auto i=b;i<e;++i)local+=i;shared.fetch_add(local,std::memory_order_relaxed);});sum=shared.load();std::cout<<"OW-JOBS-TEST items=1000000 checksum="<<sum<<" elapsed_ms="<<ms(t0,Clock::now())<<" workers="<<jobs.workerCount()<<"\n";
    std::cout<<"NOTE: These are CPU microbenchmarks, not Kepler/iGPU FPS or 60-FPS acceptance results.\n";return 0;
}

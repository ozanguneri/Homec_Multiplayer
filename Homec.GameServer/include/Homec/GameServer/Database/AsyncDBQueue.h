#pragma once
#include "Homec/GameServer/Database/DatabasePool.h"

#include <functional>
#include <queue>
#include <mutex>
#include <thread>
#include <condition_variable>
#include <atomic>
#include <string>
#include <vector>

namespace Homec::GameServer::Database
{
    // Async database write queue.
    // Game loop enqueues DB writes; a dedicated thread processes them.
    // This prevents DB writes from blocking the game tick.
    class AsyncDBQueue
    {
    public:
        using DBTask = std::function<void(DatabasePool&)>;

        AsyncDBQueue() = default;
        ~AsyncDBQueue();

        bool Start(DatabasePool* pool, uint32_t workerCount = 2);
        void Stop();

        // Enqueue a write task (non-blocking)
        void Enqueue(DBTask task);

        size_t PendingCount() const;

    private:
        void WorkerThread();

        DatabasePool* m_Pool = nullptr;
        std::vector<std::thread> m_Workers;
        std::atomic<bool> m_Running{false};

        mutable std::mutex m_Mutex;
        std::condition_variable m_CV;
        std::queue<DBTask> m_Tasks;
    };
}

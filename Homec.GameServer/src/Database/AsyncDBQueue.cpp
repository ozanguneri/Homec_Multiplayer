#include "Homec/GameServer/Database/AsyncDBQueue.h"
#include "Homec/GameServer/Log/Logger.h"

namespace Homec::GameServer::Database
{
    AsyncDBQueue::~AsyncDBQueue()
    {
        Stop();
    }

    bool AsyncDBQueue::Start(DatabasePool* pool, uint32_t workerCount)
    {
        if (!pool)
        {
            LOG_ERROR("AsyncDB", "DatabasePool is null");
            return false;
        }

        m_Pool = pool;
        m_Running = true;

        for (uint32_t i = 0; i < workerCount; i++)
            m_Workers.emplace_back(&AsyncDBQueue::WorkerThread, this);

        LOG_INFO("AsyncDB", "Started with " + std::to_string(workerCount) + " worker(s)");
        return true;
    }

    void AsyncDBQueue::Stop()
    {
        if (!m_Running.exchange(false))
            return;

        m_CV.notify_all();

        for (auto& t : m_Workers)
        {
            if (t.joinable())
                t.join();
        }
        m_Workers.clear();

        LOG_INFO("AsyncDB", "Stopped. Remaining tasks: " + std::to_string(PendingCount()));
    }

    void AsyncDBQueue::Enqueue(DBTask task)
    {
        {
            std::lock_guard lock(m_Mutex);
            m_Tasks.push(std::move(task));
        }
        m_CV.notify_one();
    }

    size_t AsyncDBQueue::PendingCount() const
    {
        std::lock_guard lock(m_Mutex);
        return m_Tasks.size();
    }

    void AsyncDBQueue::WorkerThread()
    {
        while (m_Running)
        {
            DBTask task;
            {
                std::unique_lock lock(m_Mutex);
                m_CV.wait(lock, [this] { return !m_Tasks.empty() || !m_Running; });

                if (!m_Running && m_Tasks.empty())
                    break;

                if (m_Tasks.empty())
                    continue;

                task = std::move(m_Tasks.front());
                m_Tasks.pop();
            }

            try
            {
                task(*m_Pool);
            }
            catch (const std::exception& e)
            {
                LOG_ERROR("AsyncDB", "Task exception: " + std::string(e.what()));
            }
        }

        // Drain remaining tasks on shutdown
        while (true)
        {
            DBTask task;
            {
                std::lock_guard lock(m_Mutex);
                if (m_Tasks.empty()) break;
                task = std::move(m_Tasks.front());
                m_Tasks.pop();
            }

            try
            {
                task(*m_Pool);
            }
            catch (const std::exception& e)
            {
                LOG_ERROR("AsyncDB", "Shutdown drain task exception: " + std::string(e.what()));
            }
        }
    }
}

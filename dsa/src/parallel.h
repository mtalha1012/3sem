#pragma once

#include <atomic>
#include <exception>
#include <thread>

#include "ds/vec.h"

// Jobs only run at the same time when this is on, the studio turns it on
inline std::atomic<bool> use_threads{false};

// How many of the jobs run at the same moment, one when they run one after another
inline int lanes(int count) {
    int cores = static_cast<int>(std::thread::hardware_concurrency());
    if (!use_threads || count < 2 || cores < 2) {
        return 1;
    }
    return count < cores ? count : cores;
}

// Run every job and give the answers in the same order as the jobs
// The job function gets the number of the job, and it must not change anything that another job reads
template <typename Answer, typename Job>
Vec<Answer> run_jobs(int count, const Job& job) {
    Vec<Answer> answers;
    answers.resize(count);
    int workers = lanes(count);
    if (workers == 1) {
        for (int k = 0; k < count; k++) {
            answers[k] = job(k);
        }
        return answers;
    }
    Vec<std::exception_ptr> errors;
    errors.resize(count);
    // Each worker takes the next job that nobody has started yet
    std::atomic<int> next{0};
    auto work = [&]() {
        for (int k = next++; k < count; k = next++) {
            try {
                answers[k] = job(k);
            } catch (...) {
                errors[k] = std::current_exception();
            }
        }
    };
    Vec<std::thread> pool;
    for (int w = 0; w < workers; w++) {
        pool.push(std::thread(work));
    }
    for (std::thread& t : pool) {
        t.join();
    }
    // A job that failed fails the whole call, like it would without threads
    for (const std::exception_ptr& error : errors) {
        if (error) {
            std::rethrow_exception(error);
        }
    }
    return answers;
}

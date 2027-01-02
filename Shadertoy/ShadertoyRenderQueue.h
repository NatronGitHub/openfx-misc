/* ***** BEGIN LICENSE BLOCK *****
 * This file is part of openfx-misc <https://github.com/NatronGitHub/openfx-misc>,
 * (C) 2018-2027 The Natron Developers
 *
 * openfx-misc is free software: you can redistribute it and/or modify
 * it under the terms of the GNU General Public License as published by
 * the Free Software Foundation; either version 2 of the License, or
 * (at your option) any later version.
 *
 * openfx-misc is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 * GNU General Public License for more details.
 *
 * You should have received a copy of the GNU General Public License
 * along with openfx-misc.  If not, see <http://www.gnu.org/licenses/gpl-2.0.html>
 * ***** END LICENSE BLOCK ***** */

/*
 * OFX Shadertoy plugin: the turns of the renders of a shader with feedback. Only the standard library is used
 * (tests/shadertoy/functional/render_queue.cpp).
 */

#ifndef Misc_ShadertoyRenderQueue_h
#define Misc_ShadertoyRenderQueue_h

#include <chrono>
#include <condition_variable>
#include <mutex>
#include <set>

namespace Shadertoy {

// Renders that run one at a time, the earliest frame that waits first (see RenderTurn).
struct RenderQueue
{
    std::mutex mutex; // guards the other members (CP.50)
    std::condition_variable changed;
    std::multiset<double> waiting; // the times of the renders that wait
    bool isBusy = false; // a render has its turn
};

// The turn of a render in a RenderQueue. It ends with end(), or with the scope.
class RenderTurn
{
public:
    explicit RenderTurn(RenderQueue& queue)
        : _queue(queue)
    {
    }

    ~RenderTurn()
    {
        end();
    }

    RenderTurn(const RenderTurn&) = delete;
    RenderTurn& operator=(const RenderTurn&) = delete;

    // Waits for the turn of the frame at this time, once per RenderTurn. Returns false, without the turn, if isAborted()
    // is true meanwhile: it is called without the mutex, after each turn of another render and at least every 20 ms or so.
    template <class IsAborted>
    bool wait(double time,
              IsAborted isAborted)
    {
        std::unique_lock<std::mutex> lock(_queue.mutex);
        const std::multiset<double>::iterator it = _queue.waiting.insert(time);
        bool aborted = false;
        try {
            while ( !aborted && ( _queue.isBusy || (*_queue.waiting.begin() < time) ) ) {
                _queue.changed.wait_for( lock, std::chrono::milliseconds(20) );
                lock.unlock();
                aborted = isAborted();
                lock.lock();
            }
        } catch (...) {
            if ( !lock.owns_lock() ) {
                lock.lock();
            }
            _queue.waiting.erase(it);
            lock.unlock();
            _queue.changed.notify_all();
            throw;
        }
        _queue.waiting.erase(it);
        if (!aborted) {
            _queue.isBusy = _hasTurn = true;

            return true;
        }
        lock.unlock();
        _queue.changed.notify_all(); // (this frame may have been the earliest)

        return false;
    }

    void end()
    {
        if (!_hasTurn) {
            return;
        }
        _hasTurn = false;
        {
            std::lock_guard<std::mutex> lock(_queue.mutex);
            _queue.isBusy = false;
        }
        _queue.changed.notify_all();
    }

private:
    RenderQueue& _queue;
    bool _hasTurn = false;
};

} // namespace Shadertoy

#endif // ifndef Misc_ShadertoyRenderQueue_h

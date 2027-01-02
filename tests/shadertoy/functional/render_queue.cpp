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


// functional_shadertoy_render_queue: the turns of the renders of a Shadertoy with feedback on the CPU
// (Shadertoy/ShadertoyRenderQueue.h). The image is the same in any order, so only this test can tell if the order is
// lost: each frame that comes after a later one would compute all the frames from Start Frame again.
//
// In each case, one render has its turn until all the others wait, so the result doesn't depend on the speed of the
// threads. A render that waits forever is stopped by the timeout of ctest.
//
// Prints one line per failed check, then the summary line, and exits with 0 if all passed.

#include "ShadertoyRenderQueue.h"

#include <atomic>
#include <chrono>
#include <cstddef>
#include <cstdio>
#include <stdexcept>
#include <thread>
#include <vector>

using Shadertoy::RenderQueue;
using Shadertoy::RenderTurn;

namespace {

int gFailures = 0;

void check(bool ok, const char* what)
{
    if (!ok) {
        ++gFailures;
        std::printf("FAIL: %s\n", what);
    }
}

bool never()
{
    return false;
}

// returns when this number of renders wait
void waitUntilWaiting(RenderQueue& queue, std::size_t count)
{
    for (;;) {
        {
            std::lock_guard<std::mutex> lock(queue.mutex);
            if (queue.waiting.size() == count) {
                return;
            }
        }
        std::this_thread::sleep_for( std::chrono::milliseconds(1) );
    }
}

bool isIdle(RenderQueue& queue)
{
    std::lock_guard<std::mutex> lock(queue.mutex);

    return queue.waiting.empty() && !queue.isBusy;
}

void testOrder()
{
    RenderQueue queue;
    RenderTurn first(queue);
    check(first.wait(9., never), "order: a render that is alone has its turn");
    std::vector<double> order; // written by the render that has its turn
    std::vector<std::thread> renders;
    for (double time : {5., 3., 8., 1., 7., 2., 6., 4.}) {
        renders.emplace_back([&queue, &order, time]() {
            RenderTurn turn(queue);
            if ( turn.wait(time, never) ) {
                order.push_back(time);
            }
        });
    }
    waitUntilWaiting(queue, renders.size());
    check(order.empty(), "order: no render has its turn before the first one ends");
    first.end();
    for (std::thread& render : renders) {
        render.join();
    }
    check(order == std::vector<double>({1., 2., 3., 4., 5., 6., 7., 8.}), "order: the earliest frame first");
    check(isIdle(queue), "order: the queue is empty at the end");
}

// The earliest of two renders that wait leaves without its turn: it is aborted, or its isAborted() throws.
void testLeave(bool throws)
{
    RenderQueue queue;
    RenderTurn first(queue);
    first.wait(0., never);
    std::atomic<bool> leave(false);
    bool hadTurn = false;
    bool caught = false;
    std::thread earliest([&]() {
        try {
            RenderTurn turn(queue);
            hadTurn = turn.wait(1., [&]() {
                if (leave && throws) {
                    throw std::runtime_error("isAborted");
                }

                return leave.load();
            });
        } catch (const std::runtime_error&) {
            caught = true;
        }
    });
    bool nextHadTurn = false;
    std::thread next([&]() {
        RenderTurn turn(queue);
        nextHadTurn = turn.wait(2., never);
    });
    waitUntilWaiting(queue, 2);
    leave = true;
    earliest.join(); // (the first render still has its turn)
    check(!hadTurn, throws ? "exception: no turn" : "abort: no turn");
    check(caught == throws, throws ? "exception: the caller gets it" : "abort: no exception");
    first.end();
    next.join();
    check(nextHadTurn, throws ? "exception: the next render has its turn" : "abort: the next render has its turn");
    check(isIdle(queue), throws ? "exception: the queue is empty at the end" : "abort: the queue is empty at the end");
}

// An exception in a render that has its turn ends the turn.
void testThrowInTurn()
{
    RenderQueue queue;
    try {
        RenderTurn turn(queue);
        turn.wait(1., never);
        throw std::runtime_error("render");
    } catch (const std::runtime_error&) {
    }
    check(isIdle(queue), "exception in a turn: the turn ends");
}

// Many short renders, with equal times and aborts: one turn at a time, and all of them return.
void testOneAtATime()
{
    RenderQueue queue;
    std::atomic<int> inTurn(0);
    std::atomic<bool> together(false);
    std::vector<std::thread> renders;
    for (int thread = 0; thread < 8; ++thread) {
        renders.emplace_back([&, thread]() {
            for (int i = 0; i < 100; ++i) {
                RenderTurn turn(queue);
                int calls = 0;
                if ( turn.wait((i * 7 + thread) % 5, [&]() { return (thread % 4 == 0) && (++calls > 1); }) ) {
                    if (++inTurn != 1) {
                        together = true;
                    }
                    --inTurn;
                }
            }
        });
    }
    for (std::thread& render : renders) {
        render.join();
    }
    check(!together, "many renders: one turn at a time");
    check(isIdle(queue), "many renders: the queue is empty at the end");
}

} // namespace

int main()
{
    testOrder();
    testLeave(false);
    testLeave(true);
    testThrowInTurn();
    testOneAtATime();
    std::printf("functional_shadertoy_render_queue: %d failed\n", gFailures);

    return gFailures == 0 ? 0 : 1;
}

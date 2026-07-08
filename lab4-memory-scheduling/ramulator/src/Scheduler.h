/***************************** SCHEDULER.H ***********************************
- SAFARI GROUP

This file contains the different scheduling policies and row policies that the 
memory controller can use to schedule requests.

Current Memory Scheduling Policies:

1) FCFS - First Come First Serve
        This scheduling policy schedules memory requests chronologically

2) FRFCFS - Frist Ready First Come First Serve
        This scheduling policy first checks if a request is READY(meets all 
        timing parameters), if yes then it is prioritized. If multiple requests
        are ready, they they are scheduled chronologically. Otherwise, it 
        behaves the same way as FCFS. 

3) FRFCFS_Cap - First Ready First Come First Serve Cap
       This scheduling policy behaves the same way as FRFCS, except that it has
       a cap on the number of hits you can get in a certain row. The CAP VALUE
       can be altered by changing the number for the "cap" variable in 
       line number 76. 

4) FRFCFS_PriorHit - First Ready First Come First Serve Prioritize Hits
       This scheduling policy behaves the same way as FRFCFS, except that it
       prioritizes row hits more than readiness. 

You can select which scheduler you want to use by changing the value of 
"type" variable on line number 74.

                _______________________________________

Current Row Policies:

1) Closed   - Precharges a row as soon as there are no pending references to 
              the active row.
2) ClosedAP - Closed Auto Precharge
3) Opened   - Precharges a row only if there are pending references to 
              other rows.
4) Timeout  - Precharges a row after X time if there are no pending references.
              'X' time can be changed by changing the variable timeout 
              on line number 221

*****************************************************************************/

#ifndef __SCHEDULER_H
#define __SCHEDULER_H

#include "DRAM.h"
#include "Request.h"
#include "Controller.h"
#include <vector>
#include <map>
#include <list>
#include <functional>
#include <cassert>
#include <algorithm>   // std::sort for ATLAS thread ranking
#include <utility>

using namespace std;

namespace ramulator
{

template <typename T>
class Controller;

template <typename T>
class Scheduler
{
public:
    Controller<T>* ctrl;

    enum class Type {
        FCFS, FRFCFS, FRFCFS_Cap, FRFCFS_PriorHit,
        ATLAS,   // Adaptive per-Thread Least-Attained-Service (Kim et al., HPCA 2010)
        BLISS,   // Blacklisting memory scheduler (Subramanian et al., ICCD 2014)
        MAX
    } type = Type::FRFCFS_Cap; //Change this line to change scheduling policy

    long cap = 16; //Change this line to change cap

    /* ================= ATLAS state (per-thread least-attained-service) ======
     * Default configuration from the ATLAS paper (end of Section 6):
     *   quantum length = 10M cycles, alpha (aging weight) = 0.875, T = 100K.
     * We maintain, per core:
     *   - atlas_service   : attained service in the current quantum (bytes ~ #reqs)
     *   - atlas_total     : aged total attained service (TotalAS in the paper)
     *   - atlas_rank      : lower rank == higher priority (least-attained first)
     * At each quantum boundary the total service is aged and threads are ranked.
     */
    static const long   ATLAS_QUANTUM   = 10000000; // 10M cycles
    static constexpr double ATLAS_ALPHA = 0.875;
    static const long   ATLAS_THRESHOLD = 100000;   // T: starvation threshold
    map<int, double> atlas_service;   // service attained this quantum
    map<int, double> atlas_total;     // aged total attained service
    map<int, int>    atlas_rank;      // computed thread ranking (0 == highest prio)
    long atlas_last_quantum = 0;

    /* ================= BLISS state (blacklisting) ============================
     * Default configuration from the BLISS paper (end of Section 6.5):
     *   Blacklisting Threshold = 4, Clearing Interval = 10K cycles.
     * A core becomes blacklisted once it has been served >= 4 requests in a row.
     * Non-blacklisted cores are prioritized over blacklisted ones; ties fall back
     * to FR-FCFS. Blacklists (and the run-length counter) clear every 10K cycles.
     */
    static const int  BLISS_THRESHOLD = 4;
    static const long BLISS_CLEAR_INTERVAL = 10000;
    map<int, bool> bliss_blacklist;   // is this core currently blacklisted?
    int  bliss_last_core = -1;        // last core served (for run-length)
    int  bliss_run_length = 0;        // consecutive requests served to last_core
    long bliss_last_clear = 0;

    Scheduler(Controller<T>* ctrl) : ctrl(ctrl) {}

    /* --- ATLAS: age total attained service and re-rank threads each quantum. */
    void atlas_maybe_rerank()
    {
        long clk = this->ctrl->clk;
        if (clk - atlas_last_quantum < ATLAS_QUANTUM)
            return;
        atlas_last_quantum = clk;

        // TotalAS = alpha * TotalAS + (1 - alpha) * service_this_quantum, then
        // reset the per-quantum service. Rank ascending by TotalAS (least first).
        vector<pair<double,int>> order;
        for (auto& kv : atlas_service) {
            int core = kv.first;
            atlas_total[core] = ATLAS_ALPHA * atlas_total[core]
                              + (1.0 - ATLAS_ALPHA) * kv.second;
            order.push_back({atlas_total[core], core});
            kv.second = 0.0;
        }
        sort(order.begin(), order.end());  // ascending: least attained service first
        for (size_t i = 0; i < order.size(); i++)
            atlas_rank[order[i].second] = (int)i;  // 0 == highest priority
    }

    /* --- BLISS: clear blacklists periodically. */
    void bliss_maybe_clear()
    {
        long clk = this->ctrl->clk;
        if (clk - bliss_last_clear < BLISS_CLEAR_INTERVAL)
            return;
        bliss_last_clear = clk;
        bliss_blacklist.clear();
        bliss_last_core = -1;
        bliss_run_length = 0;
    }

    /* --- Record that `req` was selected for service this cycle (updates the
     *     per-thread service counters that ATLAS and BLISS rank on). Called by
     *     the Controller right after a request is chosen. */
    void on_served(list<Request>::iterator req)
    {
        int core = req->coreid;
        // ATLAS: accumulate attained service (one request ~ one service unit).
        atlas_service[core] += 1.0;
        // BLISS: track the run-length of consecutive requests to the same core.
        if (core == bliss_last_core) {
            bliss_run_length++;
        } else {
            bliss_last_core = core;
            bliss_run_length = 1;
        }
        if (bliss_run_length >= BLISS_THRESHOLD)
            bliss_blacklist[core] = true;
    }

    list<Request>::iterator get_head(list<Request>& q)
    {
        // Advance ATLAS/BLISS epoch state before making a decision.
        if (type == Type::ATLAS) atlas_maybe_rerank();
        if (type == Type::BLISS) bliss_maybe_clear();

        // TODO make the decision at compile time
        if (type != Type::FRFCFS_PriorHit) {
            //If queue is empty, return end of queue
            if (!q.size())
                return q.end();

            //Else return based on the policy
            auto head = q.begin();
            for (auto itr = next(q.begin(), 1); itr != q.end(); itr++)
                head = compare[int(type)](head, itr);

            return head;
        }
        else { //Code to get around edge cases for FRFCFS_PriorHit
            
       //If queue is empty, return end of queue
            if (!q.size())
                return q.end();

       //Else return based on FRFCFS_PriorHit Scheduling Policy
            auto head = q.begin();
            for (auto itr = next(q.begin(), 1); itr != q.end(); itr++) {
                head = compare[int(Type::FRFCFS_PriorHit)](head, itr);
            }

            if (this->ctrl->is_ready(head) && this->ctrl->is_row_hit(head)) {
                return head;
            }

            // prepare a list of hit request
            vector<vector<int>> hit_reqs;
            for (auto itr = q.begin() ; itr != q.end() ; ++itr) {
                if (this->ctrl->is_row_hit(itr)) {
                    auto begin = itr->addr_vec.begin();
                    // TODO Here it assumes all DRAM standards use PRE to close a row
                    // It's better to make it more general.
                    auto end = begin + int(ctrl->channel->spec->scope[int(T::Command::PRE)]) + 1;
                    vector<int> rowgroup(begin, end); // bank or subarray
                    hit_reqs.push_back(rowgroup);
                }
            }
            // if we can't find proper request, we need to return q.end(),
            // so that no command will be scheduled
            head = q.end();
            for (auto itr = q.begin(); itr != q.end(); itr++) {
                bool violate_hit = false;
                if ((!this->ctrl->is_row_hit(itr)) && this->ctrl->is_row_open(itr)) {
                    // so the next instruction to be scheduled is PRE, might violate hit
                    auto begin = itr->addr_vec.begin();
                    // TODO Here it assumes all DRAM standards use PRE to close a row
                    // It's better to make it more general.
                    auto end = begin + int(ctrl->channel->spec->scope[int(T::Command::PRE)]) + 1;
                    vector<int> rowgroup(begin, end); // bank or subarray
                    for (const auto& hit_req_rowgroup : hit_reqs) {
                        if (rowgroup == hit_req_rowgroup) {
                            violate_hit = true;
                            break;
                        }  
                    }
                }
                if (violate_hit) {
                    continue;
                }
                // If it comes here, that means it won't violate any hit request
                if (head == q.end()) {
                    head = itr;
                } else {
                    head = compare[int(Type::FRFCFS)](head, itr);
                }
            }

            return head;
        }
    }

//Compare functions for each memory schedulers
private:
    typedef list<Request>::iterator ReqIter;
    function<ReqIter(ReqIter, ReqIter)> compare[int(Type::MAX)] = {
        // FCFS
        [this] (ReqIter req1, ReqIter req2) {
            if (req1->arrive <= req2->arrive) return req1;
            return req2;},

        // FRFCFS
        [this] (ReqIter req1, ReqIter req2) {
            bool ready1 = this->ctrl->is_ready(req1);
            bool ready2 = this->ctrl->is_ready(req2);

            if (ready1 ^ ready2) {
                if (ready1) return req1;
                return req2;
            }

            if (req1->arrive <= req2->arrive) return req1;
            return req2;},

        // FRFCFS_CAP
        [this] (ReqIter req1, ReqIter req2) {
            bool ready1 = this->ctrl->is_ready(req1);
            bool ready2 = this->ctrl->is_ready(req2);

            ready1 = ready1 && (this->ctrl->rowtable->get_hits(req1->addr_vec) <= this->cap);
            ready2 = ready2 && (this->ctrl->rowtable->get_hits(req2->addr_vec) <= this->cap);

            if (ready1 ^ ready2) {
                if (ready1) return req1;
                return req2;
            }

            if (req1->arrive <= req2->arrive) return req1;
            return req2;},
        // FRFCFS_PriorHit
        [this] (ReqIter req1, ReqIter req2) {
            bool ready1 = this->ctrl->is_ready(req1) && this->ctrl->is_row_hit(req1);
            bool ready2 = this->ctrl->is_ready(req2) && this->ctrl->is_row_hit(req2);

            if (ready1 ^ ready2) {
                if (ready1) return req1;
                return req2;
            }

            if (req1->arrive <= req2->arrive) return req1;
            return req2;},

        // ATLAS: Adaptive per-Thread Least-Attained-Service.
        // Priority order (Kim et al., HPCA 2010, Section 4):
        //   1. lower thread rank (= least attained service) wins;
        //   2. within the same thread/rank, fall back to FR-FCFS
        //      (ready row-buffer hits first, then older arrival).
        // A starvation threshold T de-prioritizes a thread whose oldest request
        // has waited longer than T, so it is served ahead of the ranking.
        [this] (ReqIter req1, ReqIter req2) {
            long clk = this->ctrl->clk;
            bool starve1 = (clk - req1->arrive) > ATLAS_THRESHOLD;
            bool starve2 = (clk - req2->arrive) > ATLAS_THRESHOLD;
            if (starve1 ^ starve2)
                return starve1 ? req1 : req2;     // rescue the starving request

            int r1 = atlas_rank.count(req1->coreid) ? atlas_rank[req1->coreid] : 0;
            int r2 = atlas_rank.count(req2->coreid) ? atlas_rank[req2->coreid] : 0;
            if (r1 != r2)
                return (r1 < r2) ? req1 : req2;   // least attained service first

            // same thread priority -> FR-FCFS tie-break
            bool ready1 = this->ctrl->is_ready(req1);
            bool ready2 = this->ctrl->is_ready(req2);
            if (ready1 ^ ready2)
                return ready1 ? req1 : req2;
            if (req1->arrive <= req2->arrive) return req1;
            return req2;},

        // BLISS: Blacklisting memory scheduler.
        // Priority order (Subramanian et al., ICCD 2014, Section 4):
        //   1. non-blacklisted requests are prioritized over blacklisted ones;
        //   2. within the same blacklist group, fall back to FR-FCFS.
        [this] (ReqIter req1, ReqIter req2) {
            bool bl1 = bliss_blacklist.count(req1->coreid) && bliss_blacklist[req1->coreid];
            bool bl2 = bliss_blacklist.count(req2->coreid) && bliss_blacklist[req2->coreid];
            if (bl1 ^ bl2)
                return bl1 ? req2 : req1;         // prefer the non-blacklisted app

            // same blacklist group -> FR-FCFS tie-break
            bool ready1 = this->ctrl->is_ready(req1);
            bool ready2 = this->ctrl->is_ready(req2);
            if (ready1 ^ ready2)
                return ready1 ? req1 : req2;
            if (req1->arrive <= req2->arrive) return req1;
            return req2;}
    };
};


// Row Precharge Policy
template <typename T>
class RowPolicy
{
public:
    Controller<T>* ctrl;

    enum class Type {
        Closed, ClosedAP, Opened, Timeout, MAX
    } type = Type::Opened;

    int timeout = 50;

    RowPolicy(Controller<T>* ctrl) : ctrl(ctrl) {}

    vector<int> get_victim(typename T::Command cmd)
    {
        return policy[int(type)](cmd);
    }

private:
    function<vector<int>(typename T::Command)> policy[int(Type::MAX)] = {
        // Closed
        [this] (typename T::Command cmd) -> vector<int> {
            for (auto& kv : this->ctrl->rowtable->table) {
                if (!this->ctrl->is_ready(cmd, kv.first))
                    continue;
                return kv.first;
            }
            return vector<int>();},

        // ClosedAP
        [this] (typename T::Command cmd) -> vector<int> {
            for (auto& kv : this->ctrl->rowtable->table) {
                if (!this->ctrl->is_ready(cmd, kv.first))
                    continue;
                return kv.first;
            }
            return vector<int>();},

        // Opened
        [this] (typename T::Command cmd) {
            return vector<int>();},

        // Timeout
        [this] (typename T::Command cmd) -> vector<int> {
            for (auto& kv : this->ctrl->rowtable->table) {
                auto& entry = kv.second;
                if (this->ctrl->clk - entry.timestamp < timeout)
                    continue;
                if (!this->ctrl->is_ready(cmd, kv.first))
                    continue;
                return kv.first;
            }
            return vector<int>();}
    };

};


template <typename T>
class RowTable
{
public:
    Controller<T>* ctrl;

    struct Entry {
        int row;
        int hits;
        long timestamp;
    };

    map<vector<int>, Entry> table;

    RowTable(Controller<T>* ctrl) : ctrl(ctrl) {}

    void update(typename T::Command cmd, const vector<int>& addr_vec, long clk)
    {
        auto begin = addr_vec.begin();
        auto end = begin + int(T::Level::Row);
        vector<int> rowgroup(begin, end); // bank or subarray
        int row = *end;

        T* spec = ctrl->channel->spec;

        if (spec->is_opening(cmd))
            table.insert({rowgroup, {row, 0, clk}});

        if (spec->is_accessing(cmd)) {
            // we are accessing a row -- update its entry
            auto match = table.find(rowgroup);
            assert(match != table.end());
            assert(match->second.row == row);
            match->second.hits++;
            match->second.timestamp = clk;
        } /* accessing */

        if (spec->is_closing(cmd)) {
          // we are closing one or more rows -- remove their entries
          int n_rm = 0;
          int scope;
          if (spec->is_accessing(cmd))
            scope = int(T::Level::Row) - 1; //special condition for RDA and WRA
          else
            scope = int(spec->scope[int(cmd)]);

          for (auto it = table.begin(); it != table.end();) {
            if (equal(begin, begin + scope + 1, it->first.begin())) {
              n_rm++;
              it = table.erase(it);
            }
            else
              it++;
          }

          assert(n_rm > 0);
        } /* closing */
    }

    int get_hits(const vector<int>& addr_vec, const bool to_opened_row = false)
    {
        auto begin = addr_vec.begin();
        auto end = begin + int(T::Level::Row);

        vector<int> rowgroup(begin, end);
        int row = *end;

        auto itr = table.find(rowgroup);
        if (itr == table.end())
            return 0;

        if(!to_opened_row && (itr->second.row != row))
            return 0;

        return itr->second.hits;
    }

    int get_open_row(const vector<int>& addr_vec) {
        auto begin = addr_vec.begin();
        auto end = begin + int(T::Level::Row);

        vector<int> rowgroup(begin, end);

        auto itr = table.find(rowgroup);
        if(itr == table.end())
            return -1;

        return itr->second.row;
    }
};

} /*namespace ramulator*/

#endif /*__SCHEDULER_H*/

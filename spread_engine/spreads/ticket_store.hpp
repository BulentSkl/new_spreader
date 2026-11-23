#pragma once

#include <unordered_map>
#include <memory>
#include <mutex>
#include <shared_mutex>
#include "BaseTicket.hpp"

class TicketStore {
public:
    static TicketStore& Instance() {
        static TicketStore instance;
        return instance;
    }

    void AddTicket(std::shared_ptr<BaseTicket> ticket) {
        if (!ticket) return;
        std::unique_lock<std::shared_mutex> lock(_mutex);
        _tickets[ticket->GetTicketID()] = ticket;
    }

    std::shared_ptr<BaseTicket> GetTicket(int64_t ticketID) const {
        std::shared_lock<std::shared_mutex> lock(_mutex);

        auto it = _tickets.find(ticketID);
        if (it != _tickets.end()) {        
            return it->second;
        }
        return nullptr;
    }
 
    bool Exists(int64_t ticketID) const {
        std::shared_lock<std::shared_mutex> lock(_mutex);
        return _tickets.contains(ticketID);
    }

    
    std::vector<std::shared_ptr<BaseTicket>> GetAllTickets() const {
        std::shared_lock<std::shared_mutex> lock(_mutex);
        std::vector<std::shared_ptr<BaseTicket>> all;
        all.reserve(_tickets.size());
        for (const auto& [id, ticket] : _tickets) {
            all.push_back(ticket);
        }
        return all;
    }

    void RemoveTicket(long ticketID) {
        std::unique_lock<std::shared_mutex> lock(_mutex);
        _tickets.erase(ticketID);
    }

    void HandleBookStateChange(int64_t bookID, const std::string& newState) {
        std::shared_lock<std::shared_mutex> lock(_mutex);
      
         for (const auto& [id, ticket] : _tickets) {
            if (bookID == ticket->GetSpotBook()->OrderBookID ||
                bookID == ticket->GetFutureBook()->OrderBookID)
            {
                ticket->ProcessBookState(bookID, newState);
            }
           
        }      
    }

private:
    mutable std::shared_mutex _mutex;
    std::unordered_map<int64_t , std::shared_ptr<BaseTicket>> _tickets;
     

    TicketStore() = default;
    ~TicketStore() = default;

    TicketStore(const TicketStore&) = delete;
    TicketStore& operator=(const TicketStore&) = delete;
    TicketStore(TicketStore&&) = delete;
    TicketStore& operator=(TicketStore&&) = delete;
};

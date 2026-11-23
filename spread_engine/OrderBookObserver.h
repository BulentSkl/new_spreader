#pragma once
#include <cstdint>

class IOrderBookObserver
{
private:
  /* data */
public:
  inline IOrderBookObserver(/* args */);
  virtual inline void NotifyOrderBookUpdate(uint64_t order_book_id, uint8_t change_type) = 0;
  inline ~IOrderBookObserver();
};

IOrderBookObserver::IOrderBookObserver(/* args */)
{
}

IOrderBookObserver::~IOrderBookObserver()
{
}

#include <vector>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <iostream>

class RingBuffer
{
public:
    RingBuffer(size_t capacity)
        : _buffer(capacity), _head(0), _tail(0), _size(0), _capacity(capacity) {}

    bool empty() const { return _size == 0; }
    size_t size() const { return _size; }
    size_t capacity() const { return _capacity; }

    /*bool write(const uint8_t *data, size_t len)
    {
        if (len > _capacity - _size)
            return false; // not enough space

        for (size_t i = 0; i < len; ++i)
        {
            _buffer[_tail] = data[i];
            _tail = (_tail + 1) % _capacity;
        }
        _size += len;
        return true;
    }*/

    bool write(const uint8_t *data, size_t len)
    {
        if (len > _capacity - _size)
            return false;

        size_t end_space = _capacity - _tail;
        if (len <= end_space)
        {
            std::memcpy(&_buffer[_tail], data, len);
        }
        else
        {
            //taşma varsa yazabildiğini sona yazamadıgını başa yaz..
            std::memcpy(&_buffer[_tail], data, end_space);
            std::memcpy(&_buffer[0], data + end_space, len - end_space);
        }

        _tail = (_tail + len) % _capacity;
        _size += len;
        return true;
    }

    bool peek(uint8_t *dest, size_t len, size_t offset = 0) const
    {
        if (offset + len > _size)
            return false;
        for (size_t i = 0; i < len; ++i)
        {
            size_t idx = (_head + offset + i) % _capacity;
            dest[i] = _buffer[idx];
        }
        return true;
    }

    std::optional<std::span<const uint8_t>> peek_span(size_t len, size_t offset = 0) const
    {
        if (offset + len > _size)
            return std::nullopt;

        size_t start = (_head + offset) % _capacity;

        if (start + len <= _capacity)
        {
            return std::span<const uint8_t>(&_buffer[start], len);
        }

        return std::nullopt; // wrap-around → kopya gerekiyor
    }

    bool consume(size_t len)
    {
        if (len > _size)
            return false;
        _head = (_head + len) % _capacity;
        _size -= len;

        if (_size == 0)
        {
            _head = 0;
            _tail = 0;
        }

        return true;
    }

    const uint8_t operator[](size_t idx) const
    {
        return _buffer[(_head + idx) % _capacity];
    }

private:
    std::vector<uint8_t> _buffer;
    size_t _head, _tail, _size, _capacity;
};

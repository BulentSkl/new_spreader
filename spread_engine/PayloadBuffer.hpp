#include <optional>
#include <fstream>

class PayloadBuffer
{
public:
  explicit PayloadBuffer(const std::string &filename)
      : file_name_(filename) {}

  bool append(const std::vector<uint8_t> &payload)
  { 
    std::ofstream out(file_name_, std::ios::binary | std::ios::app);
    if (!out.is_open())
      return false;

    uint16_t size = static_cast<uint16_t>(payload.size());
    out.write(reinterpret_cast<const char *>(&size), sizeof(size));
    out.write(reinterpret_cast<const char *>(payload.data()), size);
    return true;
  }

  std::optional<std::vector<uint8_t>> next()
  {
    if (!input_.is_open())
    {
      input_.open(file_name_, std::ios::binary);
      if (!input_.is_open())
        return std::nullopt;
    }

    if (input_.eof())
      return std::nullopt;

    uint16_t size = 0;
    input_.read(reinterpret_cast<char *>(&size), sizeof(size));
    if (input_.gcount() != sizeof(size))
      return std::nullopt;

    std::vector<uint8_t> buffer(size);
    input_.read(reinterpret_cast<char *>(buffer.data()), size);
    if (input_.gcount() != static_cast<std::streamsize>(size))
      return std::nullopt;

    return buffer;
  }

  void reset_read()
  {
    if (input_.is_open())
      input_.close();
  }

  void clear()
  { 
    reset_read();
    std::ofstream out(file_name_, std::ios::trunc | std::ios::binary); 
  }

  void clear_all()
  {
    reset_read();
    std::remove(file_name_.c_str());
  }

private:
  std::string file_name_;
  std::ifstream input_;
};
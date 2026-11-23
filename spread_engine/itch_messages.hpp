#pragma once
#include <cstdint>
#include <span>
#include <BinaryUtil.hpp>
#include "config.h"
#include <unordered_set>

constexpr size_t MAX_TRACKED = 2048;
struct TrackingOrderBookID
{
	std::unordered_set<uint32_t> ids;

	inline bool contains(uint32_t id) const
	{
		return ids.find(id) != ids.end();
	}
	inline bool add(uint32_t id)
	{
		return ids.insert(id).second;
	}
	inline bool remove(uint32_t id)
	{
		return ids.erase(id) > 0;
	}

	/* std::array<uint32_t, MAX_TRACKED> ids{};
	 size_t count = 0;

	 inline bool contains(uint32_t id) const
	 {
		 for (size_t i = 0; i < count; ++i)
			 if (ids[i] == id)
				 return true;
		 return false;
	 }

	 inline bool add(uint32_t id)
	 {
		 if (contains(id) || count == MAX_TRACKED)
			 return false;
		 ids[count++] = id;
		 return true;
	 }

	 inline bool remove(uint32_t id)
	 {
		 for (size_t i = 0; i < count; ++i)
			 if (ids[i] == id)
			 {
				 ids[i] = ids[--count];
				 return true;
			 }
		 return false;
	 }
	 inline void clear()
	 {
		 count = 0;
	 }*/
};

inline TrackingOrderBookID g_trackingOrderBooks;

const char Time = 'T';
const char OrderBookDirectory = 'R';
const char CombinationOrderbookLeg = 'M';
const char TickSize = 'L';
const char SystemEvent = 'S';
const char OrderBookState = 'O';
const char AddOrder = 'A';
const char AddOrderF = 'F';
const char OrderExecuted = 'E';
const char OrderExecutedWithPrice = 'C';
const char OrderReplace = 'U';
const char OrderDelete = 'D';
const char Trade = 'P';
const char ShortSellStatus = 'V';
const char EquilibriumPriceUpdate = 'Z';
const char EndOfSnapshot = 'G';
const char OrderbookFlush = 'Y';

constexpr uint8_t makeOrderBookIDOffsets(char ch)
{
	switch (ch)
	{
		//	case 'R':
	case 'M':
	case 'L':
	case 'V':
	case 'O':
	case 'Y':
	case 'Z':
		return 5;
	case 'A':
	case 'F':
	case 'E':
	case 'C':
	case 'U':
	case 'D':
		return 13;
	case 'P':
		return 26;
	default:
		return 0;
	}
}

constexpr std::array<uint8_t, 256> buildOrderBookIDOffsets()
{
	std::array<uint8_t, 256> arr{};
	for (int i = 0; i < 256; ++i)
		arr[i] = makeOrderBookIDOffsets((char)i);
	return arr;
}
constexpr auto orderBookIDOffsets = buildOrderBookIDOffsets();

#define ENSURE_MIN_SIZE(data, required_size, type_name) \
	if (data.size() < required_size)                    \
		throw std::runtime_error("Parse" type_name ": input data too short. Expected at least " + std::to_string(required_size) + ", got " + std::to_string(data.size()));

enum class ITCHMessageType : uint8_t
{
	AddOrder,
	AddOrderF,
	DeleteOrder,
	OrderExecuted,
	OrderExecutedWithPrice,
	OrderCancel,
	OrderReplace,
	OrderBookDir,
	Trade,
	OrderbookFlush,
	OrderBookState,
	ShortSellStatus,
	TickSizeTableEntry
};

struct ITCHMessageHeader
{
	ITCHMessageType type;
};
 
 
struct IMAddOrderF
{
	ITCHMessageHeader header{ITCHMessageType::AddOrderF};
	uint64_t OrderID;
	uint32_t OrderBookID;
	char Side;
	uint32_t OrderBookPosition;
	uint64_t Quantity;
	uint32_t Price;
	uint16_t OrderAttr;
	uint8_t LotType;
	uint32_t TimeStamp;
	std::array<char, 7> ParticipantID;

	IMAddOrderF()
	{
		ParticipantID.fill('\0');
	}

	IMAddOrderF(std::span<const uint8_t> &data)
	{
		constexpr size_t required_size = 4 + 8 + 4 + 1 + 4 + 8 + 4 + 2 + 1 + 7;
		ENSURE_MIN_SIZE(data, required_size, "AddOrderF");

		ParticipantID.fill('\0');

		TimeStamp = BinaryUtil::ReadUInt32(data);
		OrderID = BinaryUtil::ReadUInt64(data);
		OrderBookID = BinaryUtil::ReadUInt32(data);
		Side = BinaryUtil::ReadChar(data);
		Quantity = BinaryUtil::ReadUInt64(data);
		Price = BinaryUtil::ReadUInt32(data);
		OrderAttr = BinaryUtil::ReadUInt16(data);
		LotType = BinaryUtil::ReadUInt8(data);
		ParticipantID = BinaryUtil::ReadFixedString<7>(data);
	}
};
 

struct IMOrderbookFlush
{
	ITCHMessageHeader header{ITCHMessageType::OrderbookFlush};
	uint32_t OrderBookID;
	uint32_t TimeStamp;

	IMOrderbookFlush(const uint8_t* data)
	{
		TimeStamp =  __builtin_bswap32(*reinterpret_cast<const uint32_t*>(data));
		OrderBookID = __builtin_bswap32(*reinterpret_cast<const uint32_t*>(data + 4));
	}
};

// Layout (after msg type byte): TimeStamp(4) | OrderID(8) | OrderBookID(4) | Side(1)
struct IMDeleteOrder
{
    ITCHMessageHeader header{ITCHMessageType::DeleteOrder};
    uint32_t TimeStamp;
    uint64_t OrderID;
    uint32_t OrderBookID;
    char Side;

    IMDeleteOrder(const uint8_t* data)
    {
        TimeStamp   = __builtin_bswap32(*reinterpret_cast<const uint32_t*>(data));
        OrderID     = __builtin_bswap64(*reinterpret_cast<const uint64_t*>(data + 4));
        OrderBookID = __builtin_bswap32(*reinterpret_cast<const uint32_t*>(data + 12));
        Side        = static_cast<char>(data[16]);
    }
};

// Layout (after msg type byte): TimeStamp(4) | OrderID(8) | OrderBookID(4) | Side(1) | Quantity(8)
struct IMOrderExecuted
{
    ITCHMessageHeader header{ITCHMessageType::OrderExecuted};
    uint32_t TimeStamp;
    uint64_t OrderID;
    uint32_t OrderBookID;
    char Side;
    uint64_t Quantity;

    IMOrderExecuted(const uint8_t* data)
    {
        TimeStamp   = __builtin_bswap32(*reinterpret_cast<const uint32_t*>(data));
        OrderID     = __builtin_bswap64(*reinterpret_cast<const uint64_t*>(data + 4));
        OrderBookID = __builtin_bswap32(*reinterpret_cast<const uint32_t*>(data + 12));
        Side        = static_cast<char>(data[16]);
        Quantity    = __builtin_bswap64(*reinterpret_cast<const uint64_t*>(data + 17));
    }
};

struct IMOrderReplace
{
	ITCHMessageHeader header{ITCHMessageType::OrderReplace};
	uint64_t OrderID;
	uint32_t OrderBookID;
	char Side;
	uint32_t NewOrderBookPosition;
	uint64_t Quantity;
	uint32_t Price;
	uint16_t OrderAttr;
	uint32_t TimeStamp;
}; 

struct IMTrade
{
	ITCHMessageHeader header{ITCHMessageType::Trade};
	uint64_t MatchID;
	uint32_t ComboGroupID;
	char Side;
	uint64_t Quantity;
	uint32_t OrderBookID;
	uint32_t TradePrice;
	std::array<uint8_t, 7> Reserved1;
	std::array<uint8_t, 7> Reserved2;
	char AtCross;
	char Printable;
	uint32_t TimeStamp;

	IMTrade(std::span<const uint8_t> &data)
	{
		constexpr size_t required_size = 4 + 8 + 4 + 1 + 8 + 4 + 8 + 7 + 7 + 1 + 1;
		ENSURE_MIN_SIZE(data, required_size, "Trade");

		TimeStamp = BinaryUtil::ReadUInt32(data);
		MatchID = BinaryUtil::ReadUInt64(data);
		ComboGroupID = BinaryUtil::ReadUInt32(data);
		Side = BinaryUtil::ReadChar(data);
		Quantity = BinaryUtil::ReadUInt64(data);
		OrderBookID = BinaryUtil::ReadUInt32(data);
		Quantity = BinaryUtil::ReadUInt64(data);
		TradePrice = BinaryUtil::ReadUInt32(data);
		Reserved1 = BinaryUtil::ReadFixedBytes<7>(data);
		Reserved2 = BinaryUtil::ReadFixedBytes<7>(data);

		Printable = BinaryUtil::ReadChar(data);
		AtCross = BinaryUtil::ReadChar(data);
	}
};
struct IMOrderBookDir
{
	ITCHMessageHeader header{ITCHMessageType::OrderBookDir};
	uint32_t OrderBookID;
	std::array<char, 32> Symbol;
	std::array<char, 32> LongName;
	std::array<char, 12> ISIN;
	uint8_t Product;
	std::array<char, 3> Currency;
	uint16_t NoDecimalInPrice;
	uint16_t NoDecimalInNomValue;
	uint32_t OddLotSize;
	uint32_t RoundLotSize;
	uint32_t BlockLotSize;
	uint64_t NominalValue;
	uint8_t NoLegs;
	uint32_t UnderOrderBookID;
	uint32_t StrikePrice;
	uint32_t ExpireDate;
	uint16_t NoDecimalInStrikePrice;
	uint8_t PutOrCall;
	uint32_t TimeStamp;
	uint8_t RankingType;
	std::string PartitionName;

	IMOrderBookDir() = default;

	IMOrderBookDir(const uint8_t* data)
	{
		// Layout: TimeStamp(4) | OrderBookID(4) | Symbol(32) | LongName(32) | ISIN(12) | 
		//         Product(1) | Currency(3) | NoDecimalInPrice(2) | NoDecimalInNomValue(2) |
		//         OddLotSize(4) | RoundLotSize(4) | BlockLotSize(4) | NominalValue(8) |
		//         NoLegs(1) | UnderOrderBookID(4) | StrikePrice(4) | ExpireDate(4) |
		//         NoDecimalInStrikePrice(2) | PutOrCall(1) | RankingType(1)
		
		TimeStamp = __builtin_bswap32(*reinterpret_cast<const uint32_t*>(data));
		OrderBookID = __builtin_bswap32(*reinterpret_cast<const uint32_t*>(data + 4));
		
		// String alanları direkt kopyala
		std::memcpy(Symbol.data(), data + 8, 32);
		std::memcpy(LongName.data(), data + 40, 32);
		std::memcpy(ISIN.data(), data + 72, 12);
		
		Product = data[84];
		
		std::memcpy(Currency.data(), data + 85, 3);
		
		NoDecimalInPrice = __builtin_bswap16(*reinterpret_cast<const uint16_t*>(data + 88));
		NoDecimalInNomValue = __builtin_bswap16(*reinterpret_cast<const uint16_t*>(data + 90));
		OddLotSize = __builtin_bswap32(*reinterpret_cast<const uint32_t*>(data + 92));
		RoundLotSize = __builtin_bswap32(*reinterpret_cast<const uint32_t*>(data + 96));
		BlockLotSize = __builtin_bswap32(*reinterpret_cast<const uint32_t*>(data + 100));
		NominalValue = __builtin_bswap64(*reinterpret_cast<const uint64_t*>(data + 104));
		NoLegs = data[112];
		UnderOrderBookID = __builtin_bswap32(*reinterpret_cast<const uint32_t*>(data + 113));
		StrikePrice = __builtin_bswap32(*reinterpret_cast<const uint32_t*>(data + 117));
		ExpireDate = __builtin_bswap32(*reinterpret_cast<const uint32_t*>(data + 121));
		NoDecimalInStrikePrice = __builtin_bswap16(*reinterpret_cast<const uint16_t*>(data + 125));
		PutOrCall = data[127];
		RankingType = data[128];
	}

	std::string getSymbol() const
	{
		std::string raw(Symbol.data(), Symbol.size());
		size_t end = raw.find_last_not_of(" \t\r\n\0");
		if (end == std::string::npos)
			return "";
		return raw.substr(0, end + 1);
	}
};


struct IMAddOrder
{
    ITCHMessageHeader header{ITCHMessageType::AddOrder};
    
    // Hot-path fields (eager parsed)
    uint64_t OrderID;
    uint32_t OrderBookID;
    char Side;
    uint32_t Price;
    
    // Raw buffer - wire struct yerine (44 bytes)
    alignas(32) uint8_t raw_data[44];
    
    IMAddOrder(const uint8_t* data) 
    {
        // SIMD fast copy to raw_data
 
        // 3x 16 bytes
        _mm_storeu_si128(
            reinterpret_cast<__m128i*>(raw_data),
            _mm_loadu_si128(reinterpret_cast<const __m128i*>(data))
        );
        _mm_storeu_si128(
            reinterpret_cast<__m128i*>(raw_data + 16),
            _mm_loadu_si128(reinterpret_cast<const __m128i*>(data + 16))
        );
        _mm_storeu_si128(
            reinterpret_cast<__m128i*>(raw_data + 32),
            _mm_loadu_si128(reinterpret_cast<const __m128i*>(data + 32))
        );
 
 //       memcpy(raw_data, data, 44);
 
        
        // Parse hot fields directly from raw_data with casting
        OrderID = __builtin_bswap64(*reinterpret_cast<const uint64_t*>(raw_data + 4));
        OrderBookID = __builtin_bswap32(*reinterpret_cast<const uint32_t*>(raw_data + 12));
        Side = raw_data[16];
        Price = __builtin_bswap32(*reinterpret_cast<const uint32_t*>(raw_data + 29));
    }
    
    // Lazy getters - direct casting from raw_data
    inline uint32_t GetTimeStamp() const {
        return __builtin_bswap32(*reinterpret_cast<const uint32_t*>(raw_data));
    }
    
    inline uint32_t GetRankSeqNum() const {
        return __builtin_bswap32(*reinterpret_cast<const uint32_t*>(raw_data + 17));
    }
    
    inline uint64_t GetQuantity() const {
        return __builtin_bswap64(*reinterpret_cast<const uint64_t*>(raw_data + 21));
    }
    
    inline uint16_t GetOrderAttr() const {
        return __builtin_bswap16(*reinterpret_cast<const uint16_t*>(raw_data + 33));
    }
    
    inline uint8_t GetLotType() const {
        return raw_data[35];
    }
    
    inline uint64_t GetRankingTime() const {
        return __builtin_bswap64(*reinterpret_cast<const uint64_t*>(raw_data + 36));
    }
};


struct IMOrderBookState
{
	ITCHMessageHeader header{ITCHMessageType::OrderBookState};
	uint32_t TimeStamp;
	uint32_t OrderBookID;
	std::array<char, 20> StateName;

	IMOrderBookState() = default;

	IMOrderBookState(const uint8_t* data)
	{
		// Layout: TimeStamp(4) | OrderBookID(4) | StateName(20)
		TimeStamp = __builtin_bswap32(*reinterpret_cast<const uint32_t*>(data));
		OrderBookID = __builtin_bswap32(*reinterpret_cast<const uint32_t*>(data + 4));
		std::memcpy(StateName.data(), data + 8, 20);
	}
};

struct IMShortSellStatus
{
	ITCHMessageHeader header{ITCHMessageType::ShortSellStatus}; 
	uint32_t TimeStamp;
	uint32_t OrderBookID;
	uint8_t Restriction;

	IMShortSellStatus() = default;

	IMShortSellStatus(const uint8_t* data)
	{
		// Layout: TimeStamp(4) | OrderBookID(4) | Restriction(1)
		TimeStamp = __builtin_bswap32(*reinterpret_cast<const uint32_t*>(data));
		OrderBookID = __builtin_bswap32(*reinterpret_cast<const uint32_t*>(data + 4));
		Restriction = data[8];
	}
};

struct IMTickSizeTableEntry
{
	ITCHMessageHeader header{ITCHMessageType::TickSizeTableEntry}; 
	uint32_t TimeStamp;
	uint32_t OrderBookID;
	uint64_t TickSize;
	uint32_t PriceFrom;
	uint32_t PriceTo;

	IMTickSizeTableEntry() = default;

	IMTickSizeTableEntry(const uint8_t* data)
	{
		// Layout: TimeStamp(4) | OrderBookID(4) | TickSize(8) | PriceFrom(4) | PriceTo(4)
		TimeStamp = __builtin_bswap32(*reinterpret_cast<const uint32_t*>(data));
		OrderBookID = __builtin_bswap32(*reinterpret_cast<const uint32_t*>(data + 4));
		TickSize = __builtin_bswap64(*reinterpret_cast<const uint64_t*>(data + 8));
		PriceFrom = __builtin_bswap32(*reinterpret_cast<const uint32_t*>(data + 16));
		PriceTo = __builtin_bswap32(*reinterpret_cast<const uint32_t*>(data + 20));
	}
};
struct IMSystemEvent
{
	ITCHMessageHeader header{ITCHMessageType::OrderBookState}; // Doğru type eklenebilir
	uint32_t TimeStamp;
	char EventCode;

	IMSystemEvent() = default;

	IMSystemEvent(const uint8_t* data)
	{
		// Layout: TimeStamp(4) | EventCode(1)
		TimeStamp = __builtin_bswap32(*reinterpret_cast<const uint32_t*>(data));
		EventCode = data[4];
	}
};

struct IMTime
{
	uint32_t second;

	IMTime() = default;

	IMTime(const uint8_t* data)
	{
		// Layout: second(4)
		second = __builtin_bswap32(*reinterpret_cast<const uint32_t*>(data));
	}
};

struct IMEndOfSnapshot
{
	std::array<char, 20> SeqNumber;

	IMEndOfSnapshot() = default;

	IMEndOfSnapshot(const uint8_t* data)
	{
		// Layout: SeqNumber(20)
		std::memcpy(SeqNumber.data(), data, 20);
	}

	uint64_t getSeqNum() const
	{
		std::string seqStr(SeqNumber.data(), SeqNumber.size());
		seqStr = seqStr.substr(0, seqStr.find_last_not_of(' ') + 1);

		try
		{
			return std::stoull(seqStr);
		}
		catch (const std::exception &e)
		{
			return 0;
		}
	}
};

inline bool needParse(std::span<const uint8_t> msg, const char msgType)
{
	if (msg.size() < 5) // 1 byte tip + en az 4 byte OrderBookID
		return false;

	int8_t offset = orderBookIDOffsets[static_cast<uint8_t>(msgType)];

	// std::cout << msgType << " off: " << (int)offset << std::endl;

	if (offset <= 0)
		return true;

	uint32_t obid;
	std::memcpy(&obid, &msg[offset], 4);
	obid = __builtin_bswap32(obid);

	//	std::cout << "checking obookid:" << obid << " , " <<  g_trackingOrderBooks.contains(obid) << std::endl;

	return g_trackingOrderBooks.contains(obid);
}

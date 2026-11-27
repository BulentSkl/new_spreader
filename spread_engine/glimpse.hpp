#include "PartitionManager.hpp"
#include <iostream>
#include <fstream>
#include <chrono>
#include <cstring>
#include <itch_messages.hpp>
#include <netinet/in.h>
#include <arpa/inet.h>
#include <fcntl.h>
#include <netinet/tcp.h>
#include <sys/ioctl.h>
#include <logger/Logger.hpp>
#include <atomic>
#include <mutex>
#include <condition_variable>

 
#define MAX_EVENTS 512

typedef uintptr_t pthread_t;

// Alınan mesajları depolamak için sınıf
class MessageStore
{
public:
    std::vector<IMAddOrder> AddOrderMessages;
    std::vector<IMOrderBookDir> OrderBookDirMessages;
    std::vector<IMOrderBookState> OrderBookStateMessages;
    uint64_t LastSeqNum{0};

    void Clear()
    {
        AddOrderMessages.clear();
        OrderBookDirMessages.clear();
        OrderBookStateMessages.clear();
    }
};

class GlimpseClient
{
public:
    GlimpseClient(std::string &client_name);
    ~GlimpseClient();

    // İşlemin tamamlanıp tamamlanmadığını kontrol et
    bool IsCompleted() const { return _completed; }
    bool IsStopped() const { return _stopped; }

    // İşlemi durdur
    void Stop();
    void Run();

    // Konfigürasyon değerleri
    std::string RemoteAddress;
    std::string UserName;
    std::string Password;
    std::string ClientName;
    bool captureEnabled = false; // config: capture.glimpse
    std::string captureDir;      // config: capture.path/<timestamp>

    
    int Port;
    PartitionManager *partition;
    std::vector<std::string> *validSymbols;

    void ProcessDataFromFile();
private:
    // Gerçek işi yapan fonksiyon
    void ProcessData();
    void SendLogin();
    void ProcessAvailableMessages();
    void ProcessSingleMessage(std::span<const uint8_t> msgData);
    void ProcessReceivedData(const std::vector<uint8_t> &data);
    void ProcessSequencedMessage(char msgType, std::span<const uint8_t> msgContent);
    void ParseLoginReject(std::span<const uint8_t> msg);
    void InitializeConnection();
    void CheckCompletionStatus();
    void CleanupConnection();

    void CheckConnection();
    // Login isteği oluştur
    std::vector<uint8_t> CreateLoginRequest(uint64_t startSeq) const;

    std::chrono::time_point<std::chrono::_V2::steady_clock, std::chrono::_V2::steady_clock::duration> deadline;

    std::atomic<bool> _connected;
    std::atomic<bool> _login_sent{false};
    std::atomic<bool> _data_receive_started{false};
    std::atomic<bool> _stopped;
    std::atomic<bool> _completed;
    std::string _clientName;
    std::vector<uint8_t> totalBuffer;
    std::atomic<bool> _endOfSnapshotReceived{false};
    int _ffSocket = -1;
    int _epfd;
    int bytes_received = 0;
    uint64_t _lastSeqNum;
    std::chrono::high_resolution_clock::time_point _last_receive_time;
    std::chrono::high_resolution_clock::time_point _endTime;

    std::unique_ptr<Logger> logger;

    std::ofstream _binaryFile;
    std::string _binaryFileName;
    
    void OpenBinaryFile();
    void CloseBinaryFile();

    std::string GetCurrentTimeString() {
    auto now = std::chrono::system_clock::now();
    auto time = std::chrono::system_clock::to_time_t(now);
    std::tm tm = *std::localtime(&time);
    
    std::ostringstream oss;
    oss << std::setfill('0')
        << std::setw(2) << (tm.tm_mon + 1)  // MM
        << std::setw(2) << tm.tm_mday        // dd
        << std::setw(2) << tm.tm_hour        // HH
        << std::setw(2) << tm.tm_min;        // mm
    
    return oss.str();
}



};
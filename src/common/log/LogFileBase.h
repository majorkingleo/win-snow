#pragma once

#include <string>
#include <fstream>

class LogFileBase
{
protected:
    //  is 0 means no rotation, so we can skip the check.
    std::size_t m_max_file_size_bytes{0};
    int         m_rotate_log_files{0};

public:
    LogFileBase( std::size_t max_file_size_bytes, int rotate_log_files )
        : m_max_file_size_bytes( max_file_size_bytes ),
          m_rotate_log_files( rotate_log_files )
    {
    }

    LogFileBase() = default;

    virtual ~LogFileBase() = default;

    // returns true if log file was rotated
    bool rotate_log_files_if_needed( const std::string & log_file, std::ofstream & log );
    void rotate_log_files( const std::string & log_file, std::ofstream & log );
};
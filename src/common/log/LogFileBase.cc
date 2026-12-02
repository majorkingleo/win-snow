#include "LogFileBase.h"
#include <filesystem>
#include <CpputilsDebug.h>
#include <format.h>

using namespace Tools;

bool LogFileBase::rotate_log_files_if_needed( const std::string & log_file, std::ofstream & log )
{
    //  is 0 means no rotation, so we can skip the check.
    if ( m_max_file_size_bytes == 0 ) {
        return false;
    }

    if ( log.tellp() >= static_cast<std::streampos>( m_max_file_size_bytes ) )
    {
        log.close();

        rotate_log_files( log_file, log );
        return true;
    }

    return false;
}

void LogFileBase::rotate_log_files( const std::string & log_file, std::ofstream & log )
{
    log.close();

    auto create_log_file_name = []( const std::string & base_name, int index ) {
        if ( index == 0 ) {
            return base_name;
        } 

        auto pos = base_name.rfind( '.' );
        const auto sep = base_name.find_last_of( "/\\" );
        if ( pos == std::string::npos || ( sep != std::string::npos && pos < sep ) ) {
            return base_name + "." + std::to_string( index );
        } else {
            return Tools::format( "%s-%02d%s", base_name.substr( 0, pos ), index, base_name.substr( pos ) );
        }
    };

    // Rotate existing log files.
    for ( int i = m_rotate_log_files - 1; i >= 0; --i )
    {
        std::string old_name;

        if ( i == 0 ) {
            old_name = log_file;
        } else {
            old_name = create_log_file_name(log_file, i);
        }

        std::string new_name = create_log_file_name(log_file, i + 1);

        if ( std::filesystem::exists( old_name ) )
        {
            const auto old_log_name = std::filesystem::path(old_name).filename().string();
            const auto new_log_name = std::filesystem::path(new_name).filename().string();
            CPPDEBUG( Tools::format( "Rotating log file: renaming '%s' to '%s'", old_log_name, new_log_name ) );
            std::filesystem::rename( old_name, new_name );
        }
    }

    // Reopen the log file for new entries.
    log.open( log_file, std::ios::out | std::ios::trunc );
}
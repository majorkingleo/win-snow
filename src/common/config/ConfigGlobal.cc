#include "ConfigGlobal.h"
#include <regex>
#include <CpputilsDebug.h>
#include <format.h>

using namespace Tools;

Configfile2::SectionKey<ConfigSectionGlobal> ConfigSectionGlobal::KEY( "global" );

ConfigSectionGlobal::ConfigSectionGlobal( const std::string & name_, Configfile2 *config_file_ )
: Section( name_, config_file_ ),
  LogFile( "LogFile", Configfile2::makePathsAbsolute( "~/.serial2channel.log" ) ),
  ListenAddress( "ListenAddress", "localhost:12345" ), // [::1]:12345
  LogWorkspace( "LogWorkspace", Configfile2::makePathsAbsolute( "~/.serial2channel_workspace" ) ),
  LogSerial( "LogSerial", false ),
  LogChannelData( "LogChannelData", false ),
  AutoScanSerialPorts( "AutoScanSerialPorts", "All" ),
  MaxLogFileSize( "MaxLogFileSize", "10MB" ),
  RotateLogFiles( "RotateLogFiles", 5 ),
  RotateLogFilesOnStartup( "RotateLogFilesOnStartup", false )
{
	registerValue( &LogFile );
	registerValue( &ListenAddress );
	registerValue( &LogWorkspace );
	registerValue( &LogSerial );
	registerValue( &LogChannelData );
	registerValue( &AutoScanSerialPorts );
	registerValue( &MaxLogFileSize );
	registerValue( &RotateLogFiles );
	registerValue( &RotateLogFilesOnStartup );
}


void ConfigSectionGlobal::registerSection( Configfile2 *config_file )
{
	config_file->registerSection( new ConfigSectionGlobal(ConfigSectionGlobal::KEY.name, config_file ) );
}


bool ConfigSectionGlobal::isAutoScanSerialPortsAll() const 
{
	if( Tools::toupper(AutoScanSerialPorts.value) == "ALL" ) {
		return true;
	}

	if( Tools::strip_view(AutoScanSerialPorts.value).empty() ) {
		return true;
	}

	return false;
}

bool ConfigSectionGlobal::scanSerialPort( const std::string & port ) const 
{
	if( isAutoScanSerialPortsAll() ) {
		return true;
	}

	auto matches = [&port]( std::string_view p ) {
		if( p == port ) {
			return true;
		}

		// try regex match
		try {
			std::regex re{ std::string(p) };
			if( std::regex_match( port, re, std::regex_constants::match_default ) ) {
				return true;
			}
		} catch( const std::exception & ex ) {
			CPPDEBUG( Tools::format( "Invalid regex in AutoScanSerialPorts: %s, error: %s", p, ex.what() ) );
		}
		return false;
	};

	// Entries starting with '-' are exclusions, e.g. "All,-COM4"
	bool has_include = false;
	bool include_all = false;
	bool included = false;

	auto ports = Tools::split_and_strip_simple_view( AutoScanSerialPorts.value, ",; \t" );
	for( const auto & p : ports ) {
		if( p.empty() ) {
			continue;
		}

		if( p.front() == '-' ) {
			std::string_view excl = p.substr( 1 );
			if( !excl.empty() && matches( excl ) ) {
				return false;
			}
			continue;
		}

		has_include = true;
		if( Tools::toupper( std::string(p) ) == "ALL" ) {
			include_all = true;
		} else if( !included && matches( p ) ) {
			included = true;
		}
	}

	// only exclusions given: everything else is scanned
	if( !has_include || include_all ) {
		return true;
	}

	return included;
}

std::size_t ConfigSectionGlobal::getMaxLogFileSizeBytes() const
{
	std::string s = Tools::toupper( MaxLogFileSize.value );
	std::size_t multiplier = 1;

	if( s.ends_with("KB") ) {
		multiplier = 1024;
		s = s.substr( 0, s.size() - 2 );
	} else if( s.ends_with("MB") ) {
		multiplier = 1024 * 1024;
		s = s.substr( 0, s.size() - 2 );
	} else if( s.ends_with("GB") ) {
		multiplier = 1024 * 1024 * 1024;
		s = s.substr( 0, s.size() - 2 );
	}

	try {
		return static_cast<std::size_t>( std::stoull(s) * multiplier );
	} catch( const std::exception & ex ) {
		CPPDEBUG( Tools::format( "Invalid MaxLogFileSize value: %s, using default of 10MB. Error: %s", MaxLogFileSize.value, ex.what() ) );
		return 10 * 1024 * 1024; // default to 10MB
	}
}
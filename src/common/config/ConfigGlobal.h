#pragma once

#include "Configfile2.h"

class ConfigSectionGlobal : public Configfile2::Section
{
public:
	static Configfile2::SectionKey<ConfigSectionGlobal> KEY;

	CONFIG_SIMPLE_DECLARE_STR( LogFile );
	CONFIG_SIMPLE_DECLARE_STR( ListenAddress );
	CONFIG_SIMPLE_DECLARE_STR( LogWorkspace );
	CONFIG_SIMPLE_DECLARE_BOOL( LogSerial );
	CONFIG_SIMPLE_DECLARE_BOOL( LogChannelData );
	CONFIG_SIMPLE_DECLARE_STR( AutoScanSerialPorts );
	CONFIG_SIMPLE_DECLARE_STR( MaxLogFileSize );
	CONFIG_SIMPLE_DECLARE_INT( RotateLogFiles );
	CONFIG_SIMPLE_DECLARE_BOOL( RotateLogFilesOnStartup );

protected:	

public:
	ConfigSectionGlobal( const std::string & name_, Configfile2 *config_file_ );

	static void registerSection( Configfile2 *config_file );

	bool isAutoScanSerialPortsAll() const;

	bool scanSerialPort( const std::string & port ) const;

	std::size_t getMaxLogFileSizeBytes() const;
};



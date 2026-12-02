
#include "Configfile2.h"
#include "ConfigGlobal.h"
#include <filesystem>

#if defined(_WIN32) || defined(WIN32)
#include <cstdlib>
#else
// `linux` is a GNU-only extension and is not defined in strict (-std=c++NN)
// mode, so use the standard macros here.
#include <unistd.h>
#include <pwd.h>
#endif

using namespace Tools;
using namespace Leo;

void Configfile2::Section::read( Tools::Leo::Ini & ini ) {
	for( Value *value : values ) {
		value->read( ini, name );
	}
}

Configfile2::Section::~Section() {
	// values are members of the derived section (see registerValue), they must not be deleted here
	values.clear();
}

Configfile2::Section::Section( const std::string & name_, Configfile2 *config_file_ )
: name( name_ ),
  values(),
  config_file( config_file_ )
{

}

void Configfile2::Section::createRealtiveOrAbsolutPathFor( const std::string & IconDir,  ValueType<std::string> & Icon )
{
	std::string icon_abs_path =  Configfile2::makePathsAbsolute(Icon);

	if( !icon_abs_path.starts_with("/") ) {
		icon_abs_path = (std::filesystem::path(IconDir) / icon_abs_path).string();
	}

	Icon.value = icon_abs_path;

	CPPDEBUG( Tools::format( "%s/%s=%s", name, Icon.name, Icon.value ));
}

Configfile2* Configfile2::instance = NULL;

Configfile2* Configfile2::getInstance()
{
	return instance;
}

Configfile2* Configfile2::createInstance( const std::string & config_file )
{
	if( instance ) {
		delete instance;
	}

	instance = new Configfile2( config_file );

	return instance;
}

Configfile2::Configfile2( const std::string & config_file_ )
: config_file( config_file_ ),
  sections(),
  sections_in_init_order()
{

}

Configfile2::~Configfile2()
{
	for( auto sections_pair : sections ) {
		delete sections_pair.second;
	}

	sections.clear();
	sections_in_init_order.clear();
}

std::string Configfile2::makePathsAbsolute(const std::string & sIn) {

	std::string retPath = "";

	if (sIn.substr(0,1) == "~") {
#if defined(_WIN32) || defined(WIN32)
		const char * userProfile = std::getenv("UserProfile");
		std::string path = userProfile ? userProfile : "";
#else
		std::string path;
		if( const passwd * pw = getpwuid(getuid()) ) {
			path = pw->pw_dir;
		}
		if( path.empty() ) {
			const char * home = std::getenv("HOME");
			if( home ) {
				path = home;
			}
		}
#endif
		retPath = substitude(sIn, "~", path, 0);
	} else {
		retPath = sIn;
	}
	//std::cout << "Got |" << sIn << "| Return --> |" << retPath << "|" << std::endl;

	return retPath;
}

void Configfile2::read( bool autoUpdateIniFile )
{
	/* Call leoini */
	std::string cfgFile = makePathsAbsolute(config_file);

	std::ios_base::openmode mode = std::ios_base::in;

	if( autoUpdateIniFile ) {
		if( !std::filesystem::exists(cfgFile) ) {
			// touch it
			std::ofstream out( cfgFile );
		}

		mode |=  std::ios_base::out;
	}

	Ini ini (cfgFile, mode );

	if (!ini) {
		throw STDERR_EXCEPTION( Tools::format( "Error opening config-file '%s'", cfgFile ) );
	} else {
		CPPDEBUG( Tools::format( "Config file '%s' successfully opened.", cfgFile ) );
	}

	// official comment sign is only ';'
	ini.add_comment_sign( "#" );

	for( auto section : sections_in_init_order ) {
		section->read( ini );
	}

	if( autoUpdateIniFile ) {
		ini.write();
	}
}

void Configfile2::registerSection( Section * section ) {
	sections[section->getName()] = section;
	sections_in_init_order.push_back( section );
}

Configfile2* Configfile2::createDefaultInstaceWithAllModules( const std::string & config_file )
{
	Configfile2* instance = createInstance( config_file );

	ConfigSectionGlobal::registerSection( instance );

	return instance;
}




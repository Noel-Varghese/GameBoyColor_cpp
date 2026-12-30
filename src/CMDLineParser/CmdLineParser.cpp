#include "CmdLineParser.h"
#include <stdexcept>
#include <cstdlib>

using namespace std;

TCmdLineParser::TCmdLineParser():m_RomFileName(""), m_logLevel(-1), m_HelpReq(false), m_ForceDMG(false),m_ModelSet(false), m_Model(HwModel::DMG), m_TestMode(false) , m_MaxSeconds(120){
}
void TCmdLineParser::PrintHelpMessage(){
  cout<<"Usage: learnboy [options] [rom]" << endl;
  cout<<"options: "<<endl;
  cout<<"\t -h, --help \t\t Display this help information"<<endl;
  cout<<"\t -r, --RomFileName \t\t set the rom file path to be used"<<endl;
  cout << "\t -l, --loglevel \t\t Set the desired log level [NONE = 0, ERROR = "
          "1, WARN = 2, INFO = 3, DEBUG = 4] "
       << endl;
  cout << "\t -d, --dmg \t\t\t Run as an original Game Boy (DMG), even if the "
          "ROM supports Color"
       << endl;
  cout << "\t --model NAME \t\t\t Console model to emulate: " << ModelNames() << " (default: chosen from the ROM header)" << endl;
  cout << "\t -t, --test \t\t\t Headless test mode for Mooneye-style ROMs: no "
          "window/sound, no speed limit, exit code 0 = pass, 1 = fail, 2 = "
          "timeout, 3 = crash"
       << endl;
  cout<<"\t --screenshot FILE \t\t In test mode: when the ROM runs LD B,B, save the screen to FILE (.ppm) instead of checking registers"<<endl;
  cout<<"\t --max-seconds N \t\t In test mode give up after N emulated seconds (default 120)"<<endl;
  cout<<"\t --host \t\t\t Wait for a friend to link up (network or Bluetooth)"<<endl;
  cout<<"\t --join ADDRESS \t\t Link up with a friend who is hosting"<<endl;
  cout<<"A path with no option in front of it is considered as the rom"<<endl;
}

void TCmdLineParser::SetRomFileName(const string& name){
  m_RomFileName = name;
}

void TCmdLineParser::SetLogLevel(int LogLevel){
  m_logLevel = LogLevel;
}

bool TCmdLineParser::ParseCmdLine(int argc, char** argv){
  for(int i = 1; i<argc;i++){
    string arg = argv[i];
    if(arg == "-h" || arg == "--help"){
      m_HelpReq = true;
      PrintHelpMessage();
      return true;
    }else if(arg == "-r" || arg == "--rom" || arg == "--RomFileName"){
      if(i+1 >= argc){
	Log_ERROR(arg + " needs a value between e.g " + arg + " game.gbc or game.gb or game.dmg");
	return false;
      }
      SetRomFileName(argv[++i]);
    } else if (arg == "-d" || arg == "--dmg") {
      m_ForceDMG = true;
    }else if (arg == "--model") { 
      if (i + 1 >= argc) {
        Log_ERROR(arg + " needs a model name: " + ModelNames()); 
        return false;
      } 
      if (!ModelParse(argv[++i], m_Model)) { 
        Log_ERROR(string("unknown model: ") + argv[i] + " (expected: " + ModelNames() + ")"); 
        return false; 
      } 
      m_ModelSet = true; 
    } else if (arg == "--host") {
      m_Host = true;
    } else if (arg == "--join") {
      if (i + 1 >= argc) {
        Log_ERROR(arg + " needs an address");
        return false;
      }
      m_Join = argv[++i];
    } else if (arg == "-t" || arg == "--test") {
      m_TestMode = true;
    }else if (arg == "--screenshot") {
      if (i + 1 >= argc) {
        Log_ERROR(arg + " needs a file name");
        return false;
      }
      m_Screenshot = argv[++i];
      m_TestMode = true;
    }else if (arg == "--max-seconds") {
      if (i + 1 >= argc) {
        Log_ERROR(arg + " needs a number of seconds");
        return false;
      }
      m_MaxSeconds = atoi(argv[++i]);
      if (m_MaxSeconds <= 0) {
        Log_ERROR("--max-seconds must be a positive number");
        return false;
      }
    }
    else if(arg == "-l" || arg == "--loglevel"){
      if(i+1 >= argc){
	Log_ERROR(arg + " needs a value between 0 and 4");
	return false;
      }
      string value = argv[++i];
      size_t pos = 0;
      int level = -1;
      try{
	level = stoi(value, &pos);
      }
      catch(const exception&){
	Log_ERROR("Log level must be a number between 0 and 4: "+ value);
	return false;
      }
      if(pos != value.size() || level < 0 || level>4){
	Log_ERROR("log level must be between 0 and 4: "+value);
	return false;
      }
      SetLogLevel(level);
    }
    else if(!arg.empty() && arg[0] != '-'){
      SetRomFileName(arg);
    }else{
      Log_ERROR("unknown parameter: "+arg);
      return false;
    }
  }
  return true;
}

bool TCmdLineParser::isRomFileSet() const{
  return !m_RomFileName.empty();
}
string TCmdLineParser::getRomFileName() const{
  return m_RomFileName;
}
bool TCmdLineParser::isLogLevelSet() const{
  return m_logLevel != -1;
}
int TCmdLineParser::getLogLevel() const { return m_logLevel; }

bool TCmdLineParser::isForceDMG() const{
  return m_ForceDMG;
}

bool TCmdLineParser::isModelSet() const { return m_ModelSet; }
HwModel TCmdLineParser::getModel() const { return m_Model; }
bool TCmdLineParser::isTestMode() const{ return m_TestMode; }
int TCmdLineParser::getMaxSeconds() const { return m_MaxSeconds; }
std::string TCmdLineParser::getSS() const { return m_Screenshot;} 
bool TCmdLineParser::isHelpRequested() const{
  return m_HelpReq;
}

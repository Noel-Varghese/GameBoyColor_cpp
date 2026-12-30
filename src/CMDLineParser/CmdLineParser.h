#ifndef CMDLINEPARSER_H
#define CMDLINEPARSER_H
#include <iostream>
#include <string>
#include "../Log/logger.h"
#include "../MODEL/Model.h"

class TCmdLineParser{
  std::string m_RomFileName;
  int m_logLevel;
  bool m_HelpReq;
  bool m_ForceDMG;
  bool m_ModelSet;
  HwModel m_Model;
  std::string m_Screenshot;
  bool m_Host = false;
  std::string m_Join;
  bool m_TestMode;
  int m_MaxSeconds;

 public:
  TCmdLineParser();
  void PrintHelpMessage();
  bool ParseCmdLine(int argc, char** argv);
  void SetRomFileName(const std::string& name);
  void SetLogLevel(int LogLevel);
  bool isRomFileSet() const;
  std::string getRomFileName() const;
  bool isLogLevelSet() const;
  int getLogLevel() const;
  bool isHelpRequested() const;
  bool isForceDMG() const;
  bool isModelSet() const;
  HwModel getModel() const;
  bool isTestMode() const;
  std::string getSS() const;
  int getMaxSeconds() const;
  bool isHost() const { return m_Host; }
  const std::string &getJoin() const { return m_Join; }
};

#endif

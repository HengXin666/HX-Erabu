// XML fixtures for tst_desktopfiles (kept out of the moc-scanned file)
#pragma once

inline constexpr char kPlacesXbel[] = R"(<?xml version="1.0"?>
<xbel xmlns:bookmark="http://www.freedesktop.org/standards/desktop-bookmarks">
 <bookmark href="file:///home/hx"><title>Home</title><info><metadata owner="http://freedesktop.org">
  <bookmark:icon name="user-home"/></metadata><metadata owner="http://www.kde.org"><isSystemItem>true</isSystemItem></metadata></info></bookmark>
 <bookmark href="trash:/"><title>Trash</title></bookmark>
 <bookmark href="file:///home/hx/Hidden"><title>Hidden</title><info><metadata owner="http://www.kde.org"><IsHidden>true</IsHidden></metadata></info></bookmark>
 <bookmark href="file:///home/hx/%E4%B8%8B%E8%BD%BD"><title>下载</title></bookmark>
</xbel>)";

inline constexpr char kRecentXbel[] = R"(<?xml version="1.0"?><xbel>
<bookmark href="file:///a.txt" added="2026-01-01T00:00:00Z" modified="2026-01-02T00:00:00Z"/>
<bookmark href="file:///b.txt" added="2026-01-01T00:00:00Z" modified="2026-03-01T00:00:00.5Z"/>
<bookmark href="https://x.org/c" modified="2026-04-01T00:00:00Z"/>
<bookmark href="file:///a.txt" modified="2025-01-01T00:00:00Z"/>
</xbel>)";


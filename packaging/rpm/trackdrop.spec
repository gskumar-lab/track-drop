Name:           trackdrop
Version:        0.5.0
Release:        1%{?dist}
Summary:        Save songs, albums, and playlists as tagged audio
License:        MIT
URL:            https://github.com/gskumar-lab/track-drop
Source0:        %{url}/archive/refs/tags/v%{version}.tar.gz

BuildRequires:  cmake >= 3.21
BuildRequires:  gcc-c++
BuildRequires:  qt6-qtbase-devel
BuildRequires:  qt6-qtdeclarative-devel
Requires:       qt6-qtbase
Requires:       qt6-qtdeclarative
Requires:       qt6-qtsvg
Requires:       python3
Requires:       ffmpeg
Recommends:     yt-dlp

%description
Paste or drop any Spotify, Apple Music, YouTube, SoundCloud, or Bandcamp
song, album, or playlist link and save the music as tagged m4a, mp3, or opus.

%prep
%autosetup -n track-drop-%{version}

%build
%cmake -DCMAKE_BUILD_TYPE=Release
%cmake_build

%install
%cmake_install

%files
%license LICENSE
%{_bindir}/trackdrop
%{_datadir}/applications/trackdrop.desktop
%{_datadir}/icons/hicolor/scalable/apps/trackdrop.svg
%{_datadir}/trackdrop/

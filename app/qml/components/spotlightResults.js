.pragma library

function activateRow(root, row) {
    if (!row || !row.action)
        return;
    root.close();
    row.action();
}

function activateMedia(root, item, category) {
    if (category === "videos" || item.type === "video") {
        root.unsupportedRequested(item);
    } else if (item.type === "album" || category === "albums") {
        root.detailRequested("album", item);
    } else if (item.type === "artist" || category === "artists") {
        root.detailRequested("artist", item);
    } else if (item.type === "playlist" || category === "playlists") {
        root.detailRequested("playlist", item);
    } else {
        root.songRequested(item);
    }
}

function buildRows(root, queryText, sections) {
    const q = queryText.toLowerCase();
    const rows = [];

    const allCommands = [
        {
            id: "cmd:home",
            title: qsTranslate("SpotlightSearch", "Home"),
            subtitle: qsTranslate("SpotlightSearch", "Library and recommendations"),
            icon: "home",
            type: qsTranslate("SpotlightSearch", "Page"),
            action: () => { root.pageRequested("home"); }
        },
        {
            id: "cmd:library",
            title: qsTranslate("SpotlightSearch", "Your library"),
            subtitle: qsTranslate("SpotlightSearch", "Saved playlists and songs"),
            icon: "library-big",
            type: qsTranslate("SpotlightSearch", "Page"),
            action: () => { root.pageRequested("library"); }
        },
        {
            id: "cmd:queue",
            title: qsTranslate("SpotlightSearch", "Queue"),
            subtitle: qsTranslate("SpotlightSearch", "Upcoming playback queue"),
            icon: "music-2",
            type: qsTranslate("SpotlightSearch", "Action"),
            action: () => { root.queueRequested(); }
        },
        {
            id: "cmd:settings",
            title: qsTranslate("SpotlightSearch", "Settings"),
            subtitle: qsTranslate("SpotlightSearch", "Playback, appearance, and integrations"),
            icon: "compass",
            type: qsTranslate("SpotlightSearch", "Settings"),
            action: () => { root.settingsRequested(); }
        },
        {
            id: "cmd:docs",
            title: qsTranslate("SpotlightSearch", "Docs"),
            subtitle: qsTranslate("SpotlightSearch", "Guides for every Limusic feature"),
            icon: "book-open",
            type: qsTranslate("SpotlightSearch", "Help"),
            action: () => { root.docsRequested(); }
        },
        {
            id: "cmd:releases",
            title: qsTranslate("SpotlightSearch", "Release notes"),
            subtitle: qsTranslate("SpotlightSearch", "What changed in each Orchard release"),
            icon: "sparkles",
            type: qsTranslate("SpotlightSearch", "Help"),
            action: () => { root.releasesRequested(); }
        },
        {
            id: "cmd:support",
            title: qsTranslate("SpotlightSearch", "Report a bug"),
            subtitle: qsTranslate("SpotlightSearch", "Send a bug, idea, or feedback with a screenshot"),
            icon: "bug",
            type: qsTranslate("SpotlightSearch", "Help"),
            action: () => { root.supportRequested(); }
        }
    ];

    if (!queryText) {
        rows.push({
            id: "cmd:search",
            title: qsTranslate("SpotlightSearch", "Search Limusic"),
            subtitle: qsTranslate("SpotlightSearch", "Songs, albums, artists, and playlists"),
            icon: "search",
            type: qsTranslate("SpotlightSearch", "Page"),
            action: () => { root.pageRequested("search"); }
        });
        for (let i = 0; i < allCommands.length; ++i) {
            rows.push(allCommands[i]);
        }
        return rows;
    }

    // Search query row is king of the hill when typing
    rows.push({
        id: "cmd:full-search",
        title: qsTranslate("SpotlightSearch", "Search for “%1”").arg(queryText),
        subtitle: qsTranslate("SpotlightSearch", "Open full search results"),
        icon: "search",
        type: qsTranslate("SpotlightSearch", "Search"),
        action: () => { root.searchRequested(queryText); }
    });

    // Filter matching navigation commands
    for (let i = 0; i < allCommands.length; ++i) {
        const cmd = allCommands[i];
        const searchable = (cmd.title + " " + cmd.subtitle).toLowerCase();
        if (searchable.includes(q)) {
            rows.push(cmd);
        }
    }

    // Map live catalog sections into spotlight results
    for (let s = 0; s < sections.length; ++s) {
        const section = sections[s];
        const items = section.items || [];
        for (let i = 0; i < items.length; ++i) {
            const item = items[i];
            const sectionTitle = section.title || "";
            const credit = (item.artists || []).join(", ") || item.artist || item.subtitle || "";
            const subtitleParts = [];
            if (credit)
                subtitleParts.push(credit);
            if (sectionTitle && sectionTitle !== "Top result" && sectionTitle !== "Songs") {
                subtitleParts.push(sectionTitle);
            }

            let typeLabel = "";
            let fallbackIcon = "music-2";
            if (item.type === "song" || section.key === "songs") {
                typeLabel = qsTranslate("SpotlightSearch", "Song");
                fallbackIcon = "music-2";
            } else if (item.type === "album" || section.key === "albums") {
                typeLabel = qsTranslate("SpotlightSearch", "Album");
                fallbackIcon = "library-big";
            } else if (item.type === "artist" || section.key === "artists") {
                typeLabel = qsTranslate("SpotlightSearch", "Artist");
                fallbackIcon = "circle-user-round";
            } else if (item.type === "playlist" || section.key === "playlists") {
                typeLabel = qsTranslate("SpotlightSearch", "Playlist");
                fallbackIcon = "library-big";
            } else if (item.type === "video" || section.key === "videos") {
                typeLabel = qsTranslate("SpotlightSearch", "Video");
                fallbackIcon = "play";
            } else {
                typeLabel = item.type || "";
            }

            rows.push({
                id: "media:" + section.key + ":" + (item.id || i),
                title: item.title || qsTranslate("SpotlightSearch", "Untitled"),
                subtitle: subtitleParts.join(" • "),
                type: typeLabel,
                icon: fallbackIcon,
                artwork: item.thumbnail || "",
                item: item,
                category: section.key,
                action: () => {
                    activateMedia(root, item, section.key);
                }
            });

            if (rows.length >= 10)
                break;
        }
        if (rows.length >= 10)
            break;
    }

    return rows;
}

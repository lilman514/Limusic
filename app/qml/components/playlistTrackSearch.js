.pragma library

function normalizeText(value) {
    return String(value || "")
        .normalize("NFKD")
        .replace(/[\u0300-\u036f]/g, "")
        .toLowerCase()
        .trim();
}

function wordStartsWith(text, q) {
    const words = text.split(/\s+/);
    for (let i = 0; i < words.length; ++i) {
        if (words[i].startsWith(q))
            return true;
    }
    return false;
}

function matchScore(text, q, baseScore) {
    if (!text || !q)
        return null;
    if (text === q)
        return baseScore;
    if (text.startsWith(q))
        return baseScore + 1;
    if (wordStartsWith(text, q))
        return baseScore + 2;
    if (text.indexOf(q) !== -1)
        return baseScore + 3;
    return null;
}

function trackArtist(track, detail) {
    if (track.artists && track.artists.length) {
        const joined = track.artists.map(a => (a && a.name) ? a.name : a).filter(Boolean).join(", ");
        if (joined)
            return joined;
    }
    if (track.artist)
        return track.artist;
    return detail.author || detail.subtitle || "";
}

function computeMatches(q, tracks, detail) {
    const query = normalizeText(q);
    if (!query || !tracks || !tracks.length)
        return [];

    const results = [];
    for (let i = 0; i < tracks.length; ++i) {
        const track = tracks[i];
        const title = normalizeText(track.title);
        const artist = normalizeText(trackArtist(track, detail));
        const album = normalizeText(track.album);

        const scores = [];
        const s1 = matchScore(title, query, 0);
        if (s1 !== null) scores.push(s1);
        const s2 = matchScore(artist, query, 4);
        if (s2 !== null) scores.push(s2);
        const s3 = matchScore(album, query, 8);
        if (s3 !== null) scores.push(s3);

        if (scores.length > 0) {
            const bestScore = Math.min(...scores);
            const subtitleParts = [];
            const artistDisplay = trackArtist(track, detail);
            if (artistDisplay)
                subtitleParts.push(artistDisplay);
            if (track.album)
                subtitleParts.push(track.album);

            results.push({
                id: `${track.id || i}:${i}`,
                index: i,
                score: bestScore,
                track: track,
                title: track.title || qsTranslate("PlaylistQuickSearch", "Untitled track"),
                subtitle: subtitleParts.join(" • "),
                artwork: track.thumbnail || detail.thumbnail || ""
            });
        }
    }

    results.sort((a, b) => a.score - b.score || a.index - b.index);
    return results.slice(0, 10);
}

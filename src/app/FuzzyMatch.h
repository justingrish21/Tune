#pragma once

#include <juce_core/juce_core.h>

/**
    The command palette's matching: each word of the query must appear in the text as a
    case-insensitive subsequence ("rcd" finds "Record"). Pure, so it is unit tested.
*/
namespace tune::fuzzy
{
inline bool isWordStart (const juce::String& text, int i)
{
    if (i == 0)
        return true;

    const auto prev = text[i - 1], c = text[i];
    return juce::String (" -_/.()[]:").containsChar (prev)
            || (juce::CharacterFunctions::isLowerCase (prev) && juce::CharacterFunctions::isUpperCase (c))
            || (! juce::CharacterFunctions::isDigit (prev) && juce::CharacterFunctions::isDigit (c));
}

/// How well one word matches: -1 if its letters aren't in text in order. Consecutive
/// letters, letters at word starts and an early start score higher.
inline int scoreWord (const juce::String& word, const juce::String& text)
{
    if (word.isEmpty())
        return 0;

    const auto lowerText = text.toLowerCase();
    const auto lowerWord = word.toLowerCase();

    // Ranking: the word at a word start ("rev" in "Add Reverb"), then initials ("ar" in
    // "Add Reverb"), then the word buried in another ("ar" in "Guitar"), then scattered letters.
    const auto at = lowerText.indexOf (lowerWord);

    if (at >= 0 && isWordStart (text, at))
        return 140 + 10 * lowerWord.length() - juce::jmin (at, 20);

    {
        int from = 0, firstInitial = -1;
        bool initials = true;

        for (int i = 0; i < lowerWord.length() && initials; ++i)
        {
            int found = -1;

            for (int j = from; j < lowerText.length(); ++j)
                if (lowerText[j] == lowerWord[i] && isWordStart (text, j)) { found = j; break; }

            initials = found >= 0;
            firstInitial = firstInitial < 0 ? found : firstInitial;
            from = found + 1;
        }

        if (initials)
            return 120 + 10 * lowerWord.length() - juce::jmin (firstInitial, 20);
    }

    if (at >= 0)
        return 100 + 10 * lowerWord.length() - juce::jmin (at, 20);

    int score = 0, pos = 0, last = -2, first = -1;

    for (int i = 0; i < lowerWord.length(); ++i)
    {
        const auto c = lowerWord[i];
        int found = -1;

        // Prefer the next word start with this letter, else the next occurrence.
        for (int j = pos; j < lowerText.length(); ++j)
            if (lowerText[j] == c && isWordStart (text, j)) { found = j; break; }

        if (found < 0 || (last >= 0 && lowerText.indexOfChar (pos, c) == last + 1))
            found = lowerText.indexOfChar (pos, c);

        if (found < 0)
            return -1;

        score += 1;
        score += found == last + 1 ? 6 : 0;
        score += isWordStart (text, found) ? 8 : 0;
        first = first < 0 ? found : first;
        last = found;
        pos = found + 1;
    }

    return score - juce::jmin (first, 10);
}

/// The whole query: every word must match; -1 if one doesn't. An empty query scores 0.
inline int score (const juce::String& query, const juce::String& text)
{
    juce::StringArray words;
    words.addTokens (query, " ", {});
    words.removeEmptyStrings();
    int total = 0;

    for (auto& w : words)
    {
        const auto s = scoreWord (w, text);

        if (s < 0)
            return -1;

        total += s;
    }

    return total;
}

} // namespace tune::fuzzy

-- Le cron du cloud passe souvent : il trouve ce qui attend, et ce qui est à effacer, sans relire toute la table.
CREATE INDEX cloud_chapters_waiting ON cloud_chapters (touched_at) WHERE saved_at IS NULL AND NOT removed;
CREATE INDEX cloud_chapters_removed ON cloud_chapters (chapter_id) WHERE removed AND pages > 0;

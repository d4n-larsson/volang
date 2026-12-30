set client_min_messages = warning;
truncate users restart identity cascade;
insert into users (name, password_hash) select 'u' || lpad(i::text, 6, '0'), 'x' from generate_series(1, :users) i;
insert into follows (follower_id, followee_id)
  select distinct a, b from (select i a, 1 + floor(:users * power(random(), 2))::bigint b from generate_series(1, :users) i, generate_series(1, 30) j) f where a <> b;
insert into posts (author_id, text, tags, created_at)
  select 1 + floor(:users * random())::bigint, 'post number ' || i || case when i % 3 = 0 then ' #tag' || t else '' end,
    case when i % 3 = 0 then array['tag' || t] else '{}'::text[] end, now() - (:posts * 5 - i) * interval '1 day' / :posts
  from (select i, floor(500 * power(random(), 3))::int t from generate_series(1, :posts * 5) i) p;
insert into likes select distinct 1 + floor(:users * random())::bigint, 1 + floor(:posts * 5 * random())::bigint from generate_series(1, :posts * 10);
insert into sessions (key, name, expires_ms) select encode(sha256(convert_to('s' || i, 'utf8')), 'hex'), 'u' || lpad(i::text, 6, '0'), 9999999999999 from generate_series(1, least(200, :users)) i;
analyze;

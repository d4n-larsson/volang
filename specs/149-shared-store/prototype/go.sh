set -e
docker network create vo149 >/dev/null
docker run -d --rm --name vo149-db --network vo149 --network-alias db -e POSTGRES_DB=kvitter -e POSTGRES_PASSWORD=adminpw postgres:17.12 postgres -c shared_preload_libraries=pg_stat_statements >/dev/null
until docker exec vo149-db pg_isready -h 127.0.0.1 -d kvitter >/dev/null 2>&1; do sleep 0.3; done
D=$(cd "$(dirname "$0")" && pwd)
run="docker run --rm --network vo149 -v $D/build:/app/build:ro -v $D/pages:/app/pages:ro -w /app -e KVITTER_DB_ADMIN_PASSWORD=adminpw -e KVITTER_DB_PASSWORD=apipw -e KVITTER_TOKEN_KEY=$(printf 'ab%.0s' $(seq 32)) -e KVITTER_SMTP_URL=smtp://localhost:25 -e KVITTER_MAIL_FROM=k@localhost -e KVITTER_URL=http://localhost"
$run postgres:17.12 build/kvitter migrate
$run -d --name vo149-api -p 127.0.0.1:18149:8080 postgres:17.12 build/kvitter
